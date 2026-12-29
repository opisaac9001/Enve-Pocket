#include "display.hpp"
#include "network.hpp"
#include "board.h"
#include "pin_config.h"
#include "sticky_display.h"
#include "sticky_sht40.h"
#include "sticky_power.h"
#include "sticky_sdcard.h"
#include "gt911.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_vfs_fat.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "sdmmc_cmd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <dirent.h>
#include <strings.h>
#include <cstring>

using namespace pocket;
extern const uint8_t sampleStart[] asm("_binary_sample_epub_start");
extern const uint8_t sampleEnd[] asm("_binary_sample_epub_end");

namespace {
constexpr char tag[] = "pocket";
constexpr auto up = gpio_num_t(PIN_BTN_UP), down = gpio_num_t(PIN_BTN_DOWN), ok = gpio_num_t(PIN_BTN_OK);
GT911 touch;
sdmmc_card_t *card = nullptr;
std::vector<Text> paths{""};
Book book;
size_t selected = 0;
bool reading = false;
nvs_handle_t store = 0;
Text status, feedback, syncFolder;
bool networkReady = false;
Screen *panel = nullptr;

bool syncedBook() { return !syncFolder.empty() && paths[selected].rfind(syncFolder + "/", 0) == 0; }

void scan(const Text &path) {
    DIR *dir = opendir(path.c_str());
    if (!dir)
        return;
    while (auto entry = readdir(dir)) {
        auto name = entry->d_name;
        auto dot = strrchr(name, '.');
        if (name[0] != '.' && dot && !strcasecmp(dot, ".epub") && entry->d_type != DT_DIR)
            paths.push_back(path + "/" + name);
    }
    closedir(dir);
}

Text mountBooks() {
    if (sticky_sdcard_init() != ESP_OK)
        return "SD error";
    if (gpio_get_level(gpio_num_t(PIN_SD_DETECT)))
        return "No card";
    gpio_set_level(gpio_num_t(PIN_SD_EN), 1);
    vTaskDelay(pdMS_TO_TICKS(150));
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = gpio_num_t(PIN_SD_CS);
    esp_vfs_fat_sdmmc_mount_config_t config = {};
    config.max_files = 4;
    config.format_if_mount_failed = false;
    config.allocation_unit_size = 16384;
    esp_err_t result = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &config, &card);
    if (result != ESP_OK) {
        ESP_LOGW(tag, "Mount failed: %s", esp_err_to_name(result));
        return "SD error";
    }

    ESP_LOGI(tag, "SD mounted, %u MiB", unsigned(card->csd.capacity / 2048));
    return "SD ready";
}

void rescan(const Text &previous, bool preferSync) {
    paths.resize(1);
    selected = 0;
    syncFolder = savedProfile().folder();
    if (status != "SD ready")
        return;
    scan("/sdcard");
    scan("/sdcard/Books");
    if (!syncFolder.empty())
        scan(syncFolder);
    std::sort(paths.begin() + 1, paths.end());
    auto match = std::find(paths.begin(), paths.end(), previous);
    if (match != paths.end())
        selected = match - paths.begin();
    if (preferSync && !syncFolder.empty()) {
        for (size_t i = 1; i < paths.size(); i++) {
            if (paths[i].rfind(syncFolder + "/", 0) == 0) {
                selected = i;
                break;
            }
        }
    }
}

bool initInput() {
    gpio_config_t keys = {};
    keys.pin_bit_mask = (1ULL << up) | (1ULL << down) | (1ULL << ok);
    keys.mode = GPIO_MODE_INPUT;
    keys.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&keys));
    gpio_set_direction(gpio_num_t(PIN_TOUCH_EN), GPIO_MODE_OUTPUT);
    gpio_set_level(gpio_num_t(PIN_TOUCH_EN), 1);
    vTaskDelay(pdMS_TO_TICKS(250));
    i2c_master_bus_config_t config = {};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = gpio_num_t(PIN_TOUCH_SDA);
    config.scl_io_num = gpio_num_t(PIN_TOUCH_SCL);
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = 1;
    i2c_master_bus_handle_t bus = nullptr;
    return i2c_new_master_bus(&config, &bus) == ESP_OK &&
           touch.begin(PIN_TOUCH_INT, PIN_TOUCH_RST, 480, 800, bus);
}

enum class Action { Idle, Previous, Next, Open, Sleep, Setup, Sync };

Action input(bool hasTouch) {
    static int last = -1;
    static int64_t start = 0;
    static bool held = false;
    static GTPoint point{};
    const int key = !gpio_get_level(ok) ? 3 : !gpio_get_level(up) ? 1 : !gpio_get_level(down) ? 2 : 0;
    const int64_t now = esp_timer_get_time();
    if (last == -1) {
        if (!key)
            last = 0;
        return Action::Idle;
    }
    if (key != last) {
        int released = last;
        last = key;
        const auto duration = now - start;
        start = now;
        if (!key && duration >= 25000) {
            if (!reading && duration >= 1000000 && released != 3)
                return released == 1 ? Action::Setup : Action::Sync;
            if (released == 3)
                return Action::Open;
            return released == 1 ? Action::Previous : Action::Next;
        }
    }
    if (key == 3 && now - start > 1800000)
        return Action::Sleep;
    if (!hasTouch || key)
        return Action::Idle;
    GTPoint current{};
    int count = touch.read_points(&current, 1);
    if (count > 0) {
        held = true;
        point = current;
    } else if (count == 0 && held) {
        held = false;
        int y = 799 - std::min<int>(799, point.y);
        if (reading && y < 64)
            return Action::Open;
        if (!reading && y >= 134 && y < 526)
            return Action::Open;
        if (!reading && y >= 627 && y <= 704)
            return point.x < 240 ? Action::Setup : Action::Sync;
        if (reading || (y >= 527 && y < 586))
            return point.x < 240 ? Action::Previous : Action::Next;
    }
    return Action::Idle;
}

Text positionKey() {
    const Text &path = paths[selected];
    char key[16];
    snprintf(key, sizeof(key), "b%08x",
             unsigned(mz_crc32(0, reinterpret_cast<const unsigned char *>(path.data()), path.size())));
    return key;
}

void save(bool turned = false) {
    if (!store || book.pages.empty())
        return;
    uint64_t pos = (uint64_t(book.section) << 32) | book.page;
    esp_err_t result = ESP_OK;
    if (syncedBook()) {
        if (turned) {
            Progress saved;
            if (!readProgress(paths[selected], saved))
                feedback = "Sync before saving progress";
            else {
                saved.section = book.section;
                saved.page = book.page;
                saved.dirty = 1;
                feedback = writeProgress(paths[selected], saved) ? "Position saved   /   Sync when ready"
                                                                 : "Position save failed";
            }
        }
    } else
        result = nvs_set_u64(store, positionKey().c_str(), pos);
    if (result == ESP_OK)
        result = nvs_set_str(store, "current", paths[selected].c_str());
    if (result == ESP_OK)
        result = nvs_commit(store);
    if (result != ESP_OK)
        ESP_LOGW(tag, "Could not persist position: %s", esp_err_to_name(result));
}

void selectBook() {
    const auto &path = paths[selected];
    uint64_t pos = 0;
    if (syncedBook()) {
        Progress saved;
        if (readProgress(path, saved)) {
            pos = uint64_t(saved.section) << 32 | saved.page;
            if (saved.dirty && feedback.empty())
                feedback = "Position saved   /   Sync when ready";
        }
    } else if (store)
        nvs_get_u64(store, positionKey().c_str(), &pos);
    bool opened = book.open(selected ? path.c_str() : nullptr, sampleStart, sampleEnd - sampleStart);
    const int section = int(pos >> 32);
    if (opened && book.load(section, 1))
        book.page = std::min<size_t>(uint32_t(pos), book.pages.size() - 1);
    else if (opened && section)
        book.load(0, 1);
    if (!book.pages.empty())
        ESP_LOGI(tag, "Book %u ready, %u sections, %u pages in current section", unsigned(selected),
                 unsigned(book.count()), unsigned(book.pages.size()));
    else {
        book.title = selected ? latin(path.substr(path.rfind('/') + 1).c_str()) : "Sample";
        ESP_LOGW(tag, "Book %u unavailable", unsigned(selected));
    }
}

void render(Screen &screen, bool partial, const Text &notice = {}) {
    if (reading)
        screen.read(book, notice);
    else
        screen.hearth(book, selected, paths.size(), status, feedback, !syncFolder.empty());
    esp_err_t result = partial ? sticky_display_refresh_partial() : sticky_display_refresh_monochrome();
    if (result != ESP_OK)
        ESP_LOGE(tag, "Panel error: %s", esp_err_to_name(result));
    else
        ESP_LOGI(tag, "Displayed %s section=%d page=%u, %s", reading ? "reader" : "Hearth",
                 book.section + 1, unsigned(book.page + 1), sticky_display_last_refresh_mode());
}
void runSync(bool pair) {
    if (!networkReady) {
        feedback = "Wi-Fi unavailable";
        return;
    }
    if (status != "SD ready" && !pair) {
        feedback = "Insert microSD and restart";
        return;
    }
    Text previous = paths[selected];
    Profile profile = savedProfile();
    if (pair || profile.account.empty()) {
        profile = {};
        feedback = setup(profile);
        if (!feedback.empty()) {
            rescan(previous, false);
            selectBook();
            return;
        }
    }
    int count = 0;
    feedback = connectWifi(profile);
    if (feedback.empty()) {
        if (status == "SD ready")
            feedback = sync(profile, "/sdcard/Enve", count);
        else
            feedback = "Insert microSD and set up again";
    }
    wifiOff();
    if (feedback.empty())
        feedback = count ? std::to_string(count) + " downloaded   /   Synced" : "Up to date";
    ESP_LOGI(tag, "Sync result: %s, downloaded=%d", feedback.c_str(), count);
    rescan(previous, count > 0 && previous.empty());
    selectBook();
}
} // namespace

namespace pocket {
void report(const Text &title, const Text &detail) {
    panel->message(title, detail);
    sticky_display_refresh_partial();
}
void showSetup(const Text &name, const Text &key, bool joined) {
    panel->pairing(name, key, joined);
    ESP_ERROR_CHECK_WITHOUT_ABORT(sticky_display_refresh_monochrome());
    ESP_LOGI(tag, "Setup QR step %d", joined ? 2 : 1);
}
bool cancelRequested() { return !gpio_get_level(ok); }
Choice resolveConflict(const Text &title, double local, double remote) {
    char stats[90];
    snprintf(stats, sizeof(stats), "Up   Pocket %.1f%%    /    Down   Server %.1f%%", local, remote);
    panel->message("Keep which place?", title, stats, "AI   Skip this book");
    sticky_display_refresh_monochrome();
    auto end = esp_timer_get_time() + 60000000;
    while (esp_timer_get_time() < end) {
        vTaskDelay(pdMS_TO_TICKS(50));
        auto key = !gpio_get_level(up)     ? up
                   : !gpio_get_level(down) ? down
                   : !gpio_get_level(ok)   ? ok
                                           : GPIO_NUM_NC;
        if (key == GPIO_NUM_NC)
            continue;
        while (!gpio_get_level(key) && esp_timer_get_time() < end)
            vTaskDelay(pdMS_TO_TICKS(30));
        if (esp_timer_get_time() >= end)
            break;
        return key == up ? Choice::Local : key == down ? Choice::Server : Choice::Skip;
    }
    return Choice::Skip;
}
} // namespace pocket

extern "C" void app_main() {
    ESP_LOGI(tag, "Enve Pocket %s", esp_app_get_description()->version);
    ESP_ERROR_CHECK(board_init());
    sticky_sht40_init(board_sensor_i2c_bus());
    ESP_ERROR_CHECK(sticky_display_init());
    Screen screen(*sticky_display_canvas());
    panel = &screen;
    status = mountBooks();
    const bool hasTouch = initInput();
    ESP_LOGI(tag, "Touch %s, SD status: %s", hasTouch ? "ready" : "unavailable", status.c_str());
    char path[288]{};
    size_t size = sizeof(path);
    uint8_t seen = 0;
    if (nvs_flash_init() == ESP_OK && nvs_open("enve_pocket", NVS_READWRITE, &store) == ESP_OK) {
        if (nvs_get_str(store, "current", path, &size) != ESP_OK)
            path[0] = 0;
        nvs_get_u8(store, "welcome", &seen);
        networkReady = networking();
    } else
        ESP_LOGW(tag, "Position storage unavailable");
    rescan(path, false);
    if (!networkReady)
        feedback = "Wi-Fi unavailable";
    if (networkReady && seen < 5 && status == "SD ready") {
        nvs_set_u8(store, "welcome", 5);
        nvs_commit(store);
        runSync(true);
    } else
        selectBook();
    render(screen, false);
    auto idle = esp_timer_get_time();
    bool standby = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(30));
        auto action = input(hasTouch);
        auto elapsed = esp_timer_get_time() - idle;
        if (action == Action::Sleep || elapsed >= 600000000) {
            save();
            sticky_display_sleep();
            sticky_power_enter_deep_sleep();
        }
        if (action == Action::Idle) {
            if (!standby && elapsed >= 1000000) {
                sticky_display_standby();
                standby = true;
            }
            continue;
        }
        Text notice;
        const bool wasReading = reading;
        if (action == Action::Setup || action == Action::Sync) {
            runSync(action == Action::Setup);
        } else if (action == Action::Open) {
            if (book.pages.empty())
                continue;
            reading = !reading;
            save();
        } else {
            const int delta = action == Action::Next ? 1 : -1;
            if (reading) {
                if (book.turn(delta))
                    save(true);
                else if (delta == 1)
                    notice =
                        book.section + 1 == int(book.count()) ? "End of book" : "Cannot load section";
                else
                    notice = book.section == 0 ? "First page" : "Cannot load section";
            } else if (paths.size() > 1) {
                feedback.clear();
                selected = (selected + paths.size() + delta) % paths.size();
                selectBook();
            } else
                continue;
        }
        render(screen, wasReading && reading, notice);
        idle = esp_timer_get_time();
        standby = false;
    }
}
