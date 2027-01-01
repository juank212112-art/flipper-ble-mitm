#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_box.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/loading.h>
#include <notification/notification_messages.h>
#include "protocol.h"
#include "uart_helper.h"

#define MAX_DEVICES    20
#define MAX_LOG_SIZE   2048
#define TAG            "BLE_MITM"

typedef enum {
    ViewSubmenu,
    ViewScanResults,
    ViewMitmLog,
    ViewLoading,
} AppView;

typedef enum {
    AppStateIdle,
    AppStateScanning,
    AppStateMitmActive,
} AppState;

typedef struct {
    char name[33];
    uint8_t addr[6];
    int8_t rssi;
    uint8_t addr_type;
} DeviceEntry;

typedef struct {
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    Submenu* scan_submenu;
    TextBox* log_textbox;
    Loading* loading;

    UartHelper* uart;
    FuriThread* rx_thread;

    AppState state;
    bool esp32_connected;
    bool running;

    DeviceEntry devices[MAX_DEVICES];
    int device_count;
    int selected_target;

    char log_buf[MAX_LOG_SIZE];
    int log_pos;
    FuriMutex* log_mutex;
} BleApp;

static void log_append(BleApp* app, const char* fmt, ...) {
    furi_mutex_acquire(app->log_mutex, FuriWaitForever);
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(app->log_buf + app->log_pos,
                           MAX_LOG_SIZE - app->log_pos, fmt, args);
    va_end(args);
    if(written > 0) {
        app->log_pos += written;
        if(app->log_pos >= MAX_LOG_SIZE - 64) {
            memmove(app->log_buf, app->log_buf + app->log_pos / 2, app->log_pos / 2);
            app->log_pos /= 2;
            app->log_buf[app->log_pos] = '\0';
        }
    }
    furi_mutex_release(app->log_mutex);
}

static int32_t rx_thread_worker(void* ctx) {
    BleApp* app = ctx;
    uint8_t cmd;
    uint8_t payload[PROTO_MAX_PAYLOAD];
    uint16_t len;

    while(app->running) {
        if(!uart_receive(app->uart, &cmd, payload, &len, 100)) continue;

        switch(cmd) {
            case RSP_PONG:
                app->esp32_connected = true;
                FURI_LOG_I(TAG, "ESP32 connected (pong)");
                break;

            case RSP_SCAN_RESULT: {
                if(app->device_count >= MAX_DEVICES) break;
                ScanResult* sr = (ScanResult*)payload;
                DeviceEntry* dev = &app->devices[app->device_count];
                memcpy(dev->addr, sr->addr, 6);
                dev->rssi = sr->rssi;
                dev->addr_type = sr->addr_type;
                memset(dev->name, 0, sizeof(dev->name));
                if(sr->name_len > 0) {
                    memcpy(dev->name, sr->name,
                           sr->name_len < 32 ? sr->name_len : 32);
                } else {
                    snprintf(dev->name, sizeof(dev->name),
                            "%02X:%02X:%02X:%02X:%02X:%02X",
                            sr->addr[0], sr->addr[1], sr->addr[2],
                            sr->addr[3], sr->addr[4], sr->addr[5]);
                }
                app->device_count++;
                break;
            }

            case RSP_SCAN_DONE:
                app->state = AppStateIdle;
                FURI_LOG_I(TAG, "Scan done, %d devices", app->device_count);
                view_dispatcher_send_custom_event(app->view_dispatcher, 100);
                break;

            case RSP_MITM_STARTED:
                app->state = AppStateMitmActive;
                log_append(app, "MITM active\n");
                view_dispatcher_send_custom_event(app->view_dispatcher, 200);
                break;

            case RSP_MITM_STOPPED:
                app->state = AppStateIdle;
                log_append(app, "MITM stopped\n");
                break;

            case RSP_MITM_DATA: {
                MitmData* d = (MitmData*)payload;
                const char* dir = d->direction == 0 ? "C->S" : "S->C";
                log_append(app, "[%s] h:0x%04X len:%d ", dir, d->handle, d->data_len);
                for(uint16_t i = 0; i < d->data_len && i < 16; i++) {
                    log_append(app, "%02X", d->data[i]);
                }
                if(d->data_len > 16) log_append(app, "...");
                log_append(app, "\n");
                view_dispatcher_send_custom_event(app->view_dispatcher, 201);
                break;
            }

            case RSP_MITM_ERROR:
                log_append(app, "ERROR: MITM failed\n");
                app->state = AppStateIdle;
                break;

            default:
                FURI_LOG_W(TAG, "Unknown response: 0x%02X", cmd);
                break;
        }
    }

    return 0;
}

// Menu callbacks
static void menu_callback(void* ctx, uint32_t index) {
    BleApp* app = ctx;
    switch(index) {
        case 0: // Scan
            app->device_count = 0;
            app->state = AppStateScanning;
            view_dispatcher_switch_to_view(app->view_dispatcher, ViewLoading);
            uart_send_simple(app->uart, CMD_SCAN_START);
            break;
        case 1: // View Log
            furi_mutex_acquire(app->log_mutex, FuriWaitForever);
            text_box_set_text(app->log_textbox, app->log_buf);
            furi_mutex_release(app->log_mutex);
            view_dispatcher_switch_to_view(app->view_dispatcher, ViewMitmLog);
            break;
        case 2: // Stop MITM
            if(app->state == AppStateMitmActive) {
                uart_send_simple(app->uart, CMD_MITM_STOP);
            }
            break;
    }
}

static void scan_result_callback(void* ctx, uint32_t index) {
    BleApp* app = ctx;
    if((int)index >= app->device_count) return;
    app->selected_target = index;
    uint8_t payload[1] = {(uint8_t)index};
    uart_send_cmd(app->uart, CMD_MITM_START, payload, 1);
    log_append(app, "Starting MITM: %s\n", app->devices[index].name);
    view_dispatcher_switch_to_view(app->view_dispatcher, ViewMitmLog);
}

static bool nav_callback(void* ctx) {
    UNUSED(ctx);
    return false;
}

static bool custom_event_callback(void* ctx, uint32_t event) {
    BleApp* app = ctx;
    if(event == 100) {
        // Scan done — populate results submenu
        submenu_reset(app->scan_submenu);
        for(int i = 0; i < app->device_count; i++) {
            char label[48];
            snprintf(label, sizeof(label), "%s (%ddBm)",
                    app->devices[i].name, app->devices[i].rssi);
            submenu_add_item(app->scan_submenu, label, i, scan_result_callback, app);
        }
        view_dispatcher_switch_to_view(app->view_dispatcher, ViewScanResults);
    } else if(event == 200 || event == 201) {
        furi_mutex_acquire(app->log_mutex, FuriWaitForever);
        text_box_set_text(app->log_textbox, app->log_buf);
        furi_mutex_release(app->log_mutex);
    }
    return true;
}

static uint32_t submenu_exit(void* ctx) {
    UNUSED(ctx);
    return ViewSubmenu;
}

static uint32_t app_exit(void* ctx) {
    UNUSED(ctx);
    return VIEW_NONE;
}

int32_t ble_mitm_app(void* p) {
    UNUSED(p);
    BleApp* app = malloc(sizeof(BleApp));
    memset(app, 0, sizeof(BleApp));
    app->log_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->running = true;
    snprintf(app->log_buf, MAX_LOG_SIZE, "BLE MITM Ready\nConnect ESP32 to GPIO\n");
    app->log_pos = strlen(app->log_buf);

    // UART
    app->uart = uart_helper_alloc();

    // GUI
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_enable_queue(app->view_dispatcher);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, custom_event_callback);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, nav_callback);

    // Main menu
    app->submenu = submenu_alloc();
    submenu_add_item(app->submenu, "Scan BLE Devices", 0, menu_callback, app);
    submenu_add_item(app->submenu, "View MITM Log", 1, menu_callback, app);
    submenu_add_item(app->submenu, "Stop MITM", 2, menu_callback, app);
    view_set_previous_callback(submenu_get_view(app->submenu), app_exit);
    view_dispatcher_add_view(app->view_dispatcher, ViewSubmenu, submenu_get_view(app->submenu));

    // Scan results
    app->scan_submenu = submenu_alloc();
    view_set_previous_callback(submenu_get_view(app->scan_submenu), submenu_exit);
    view_dispatcher_add_view(app->view_dispatcher, ViewScanResults, submenu_get_view(app->scan_submenu));

    // Log
    app->log_textbox = text_box_alloc();
    text_box_set_font(app->log_textbox, TextBoxFontText);
    view_set_previous_callback(text_box_get_view(app->log_textbox), submenu_exit);
    view_dispatcher_add_view(app->view_dispatcher, ViewMitmLog, text_box_get_view(app->log_textbox));

    // Loading
    app->loading = loading_alloc();
    view_set_previous_callback(loading_get_view(app->loading), submenu_exit);
    view_dispatcher_add_view(app->view_dispatcher, ViewLoading, loading_get_view(app->loading));

    // Open GUI
    Gui* gui = furi_record_open(RECORD_GUI);
    view_dispatcher_attach_to_gui(app->view_dispatcher, gui, ViewDispatcherTypeFullscreen);

    // RX thread
    app->rx_thread = furi_thread_alloc_ex("ble_mitm_rx", 2048, rx_thread_worker, app);
    furi_thread_start(app->rx_thread);

    // Ping ESP32
    uart_send_simple(app->uart, CMD_PING);

    // Start on main menu
    view_dispatcher_switch_to_view(app->view_dispatcher, ViewSubmenu);
    view_dispatcher_run(app->view_dispatcher);

    // Cleanup
    app->running = false;
    furi_thread_join(app->rx_thread);
    furi_thread_free(app->rx_thread);

    if(app->state == AppStateMitmActive) {
        uart_send_simple(app->uart, CMD_MITM_STOP);
    }

    view_dispatcher_remove_view(app->view_dispatcher, ViewSubmenu);
    view_dispatcher_remove_view(app->view_dispatcher, ViewScanResults);
    view_dispatcher_remove_view(app->view_dispatcher, ViewMitmLog);
    view_dispatcher_remove_view(app->view_dispatcher, ViewLoading);

    submenu_free(app->submenu);
    submenu_free(app->scan_submenu);
    text_box_free(app->log_textbox);
    loading_free(app->loading);
    view_dispatcher_free(app->view_dispatcher);

    furi_record_close(RECORD_GUI);
    uart_helper_free(app->uart);
    furi_mutex_free(app->log_mutex);
    free(app);

    return 0;
}
