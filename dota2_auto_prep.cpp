/*
 * Dota 2 Auto-Prep (Fast Native C++17 Edition)
 * --------------------------------------------
 * Automates three pre-match UI steps in Dota 2 using direct OS-level APIs
 * (no Python overhead, no external dependencies):
 *   1. Detects the green Accept popup and clicks Accept.
 *   2. Filters, selects, and locks your preselected hero.
 *   3. Opens the shop and buys a preset or custom starting item loadout (<= 600g).
 *
 * Hero roster, item prices, and 600g starting gold are sourced from:
 *   https://liquipedia.net/dota2/Category:Heroes
 *   https://liquipedia.net/dota2/Portal:Items
 *   https://liquipedia.net/dota2/Gold
 *
 * Build on Windows (produces a single standalone .exe):
 *   MinGW-w64:  g++ -std=c++17 -O2 -static dota2_auto_prep.cpp -o dota2_auto_prep.exe -lgdi32 -luser32
 *   MSVC:       cl /std:c++17 /O2 /EHsc dota2_auto_prep.cpp user32.lib gdi32.lib
 *
 * Build on Linux (simulation/test or extend with xdotool):
 *   g++ -std=c++17 -O2 dota2_auto_prep.cpp -o dota2_auto_prep
 *
 * Safety:
 *   - Dry Run mode is ON by default so you can verify everything safely.
 *   - Moving the mouse to the top-left corner (0..5, 0..5) immediately aborts.
 *   - Uses screen-level input only (no memory reading, injection, or packet edits).
 */

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static constexpr int STARTING_GOLD = 600;
static constexpr const char* CONFIG_FILE = "dota2_autoprep_cpp.cfg";

struct ItemEntry {
    std::string name;
    int qty;
    int cost;
};

struct NormCoord {
    double x;
    double y;
};

struct Config {
    std::string hero = "Juggernaut";
    std::string backup_hero = "Wraith King";
    std::string active_loadout = "Safe Lane Core (Melee)";
    std::string shop_hotkey = "F4";
    bool auto_accept = true;
    bool auto_pick = true;
    bool auto_buy = true;
    bool dry_run = true;
    int poll_ms = 250;            // Fast 4 Hz polling (low CPU)
    int pick_delay_ms = 6000;
    int buy_delay_ms = 3000;
    int click_delay_ms = 120;
    std::map<std::string, NormCoord> coords = {
        {"accept_button",     {0.500, 0.495}},
        {"hero_card",         {0.165, 0.255}},
        {"lock_in_button",    {0.760, 0.785}},
        {"shop_search",       {0.855, 0.145}},
        {"shop_first_result", {0.855, 0.205}},
    };
    std::map<std::string, std::vector<ItemEntry>> loadouts;
};

// ---------------------------------------------------------------------------
// Reference data from Liquipedia Dota 2 Wiki
// ---------------------------------------------------------------------------
static const std::vector<std::string> HEROES = {
    "Abaddon", "Alchemist", "Ancient Apparition", "Anti-Mage", "Arc Warden",
    "Axe", "Bane", "Batrider", "Beastmaster", "Bex & Bogg", "Bloodseeker",
    "Bounty Hunter", "Brewmaster", "Bristleback", "Broodmother",
    "Centaur Warrunner", "Chaos Knight", "Chen", "Clinkz", "Clockwerk",
    "Crystal Maiden", "Dark Seer", "Dark Willow", "Dawnbreaker", "Dazzle",
    "Death Prophet", "Disruptor", "Doom", "Dragon Knight", "Drow Ranger",
    "Earth Spirit", "Earthshaker", "Elder Titan", "Ember Spirit",
    "Enchantress", "Enigma", "Faceless Void", "Grimstroke", "Gyrocopter",
    "Hoodwink", "Huskar", "Invoker", "Io", "Jakiro", "Juggernaut",
    "Keeper of the Light", "Kez", "Kunkka", "Largo", "Legion Commander",
    "Leshrac", "Lich", "Lifestealer", "Lina", "Lion", "Lone Druid", "Luna",
    "Lycan", "Magnus", "Marci", "Mars", "Medusa", "Meepo", "Mirana",
    "Monkey King", "Morphling", "Muerta", "Naga Siren", "Nature's Prophet",
    "Necrophos", "Night Stalker", "Nyx Assassin", "Ogre Magi", "Omniknight",
    "Oracle", "Outworld Destroyer", "Pangolier", "Phantom Assassin",
    "Phantom Lancer", "Phoenix", "Primal Beast", "Puck", "Pudge", "Pugna",
    "Queen of Pain", "Razor", "Riki", "Ringmaster", "Rubick", "Sand King",
    "Shadow Demon", "Shadow Fiend", "Shadow Shaman", "Silencer",
    "Skywrath Mage", "Slardar", "Slark", "Snapfire", "Sniper", "Spectre",
    "Spirit Breaker", "Storm Spirit", "Sven", "Techies", "Templar Assassin",
    "Terrorblade", "Tidehunter", "Timbersaw", "Tinker", "Tiny",
    "Treant Protector", "Troll Warlord", "Tusk", "Underlord", "Undying",
    "Ursa", "Vengeful Spirit", "Venomancer", "Viper", "Visage",
    "Void Spirit", "Warlock", "Weaver", "Windranger", "Winter Wyvern",
    "Witch Doctor", "Wraith King", "Zeus"
};

static const std::map<std::string, int> ITEM_CATALOG = {
    {"Tango", 90}, {"Healing Salve", 100}, {"Clarity", 60},
    {"Enchanted Mango", 65}, {"Faerie Fire", 65}, {"Blood Grenade", 50},
    {"Observer Ward", 0}, {"Sentry Ward", 50}, {"Smoke of Deceit", 50},
    {"Dust of Appearance", 80}, {"Infused Raindrops", 225},
    {"Town Portal Scroll", 100}, {"Iron Branch", 55}, {"Circlet", 155},
    {"Gauntlets of Strength", 140}, {"Slippers of Agility", 140},
    {"Mantle of Intelligence", 140}, {"Crown", 450}, {"Quelling Blade", 100},
    {"Ring of Protection", 175}, {"Orb of Blight", 300}, {"Orb of Frost", 300},
    {"Orb of Venom", 350}, {"Blades of Attack", 450}, {"Magic Stick", 200},
    {"Boots of Speed", 500}, {"Wind Lace", 225}, {"Fluffy Hat", 250},
    {"Ring of Regen", 175}, {"Sage's Mask", 175}, {"Bracer", 505},
    {"Wraith Band", 505}, {"Null Talisman", 505}, {"Magic Wand", 460},
    {"Headdress", 425}, {"Buckler", 425}, {"Ring of Basilius", 425},
};

static void init_default_loadouts(Config& cfg) {
    cfg.loadouts = {
        {"Safe Lane Core (Melee)", {
            {"Quelling Blade", 1, 100}, {"Tango", 1, 90},
            {"Slippers of Agility", 1, 140}, {"Circlet", 1, 155},
            {"Iron Branch", 2, 55},
        }},
        {"Safe Lane Core (Ranged)", {
            {"Tango", 1, 90}, {"Slippers of Agility", 1, 140},
            {"Circlet", 1, 155}, {"Iron Branch", 2, 55},
            {"Faerie Fire", 1, 65},
        }},
        {"Mid Lane", {
            {"Tango", 1, 90}, {"Circlet", 1, 155}, {"Iron Branch", 3, 55},
            {"Faerie Fire", 1, 65}, {"Clarity", 1, 60},
        }},
        {"Offlane Core", {
            {"Quelling Blade", 1, 100}, {"Tango", 1, 90},
            {"Gauntlets of Strength", 1, 140}, {"Circlet", 1, 155},
            {"Iron Branch", 2, 55},
        }},
        {"Support (Pos 4 / 5)", {
            {"Observer Ward", 1, 0}, {"Sentry Ward", 1, 50},
            {"Blood Grenade", 1, 50}, {"Tango", 1, 90},
            {"Magic Stick", 1, 200}, {"Iron Branch", 2, 55},
            {"Clarity", 1, 60},
        }},
    };
}

static int loadout_cost(const std::vector<ItemEntry>& items) {
    int sum = 0;
    for (const auto& i : items) sum += i.qty * i.cost;
    return sum;
}

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// ---------------------------------------------------------------------------
// Config persistence (simple flat key=value file, zero JSON lib needed)
// ---------------------------------------------------------------------------
static void save_config(const Config& cfg) {
    std::ofstream out(CONFIG_FILE);
    if (!out) return;
    out << "hero=" << cfg.hero << "\n";
    out << "backup_hero=" << cfg.backup_hero << "\n";
    out << "active_loadout=" << cfg.active_loadout << "\n";
    out << "shop_hotkey=" << cfg.shop_hotkey << "\n";
    out << "auto_accept=" << (cfg.auto_accept ? 1 : 0) << "\n";
    out << "auto_pick=" << (cfg.auto_pick ? 1 : 0) << "\n";
    out << "auto_buy=" << (cfg.auto_buy ? 1 : 0) << "\n";
    out << "dry_run=" << (cfg.dry_run ? 1 : 0) << "\n";
    out << "poll_ms=" << cfg.poll_ms << "\n";
    out << "pick_delay_ms=" << cfg.pick_delay_ms << "\n";
    out << "buy_delay_ms=" << cfg.buy_delay_ms << "\n";
    for (const auto& [k, v] : cfg.coords) {
        out << "coord:" << k << "=" << std::fixed << std::setprecision(4)
            << v.x << "," << v.y << "\n";
    }
    for (const auto& [lname, items] : cfg.loadouts) {
        for (const auto& it : items) {
            out << "item:" << lname << "|" << it.name << "|"
                << it.qty << "|" << it.cost << "\n";
        }
    }
}

static void load_config(Config& cfg) {
    init_default_loadouts(cfg);
    std::ifstream in(CONFIG_FILE);
    if (!in) return;

    std::map<std::string, std::vector<ItemEntry>> loaded_items;
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty()) continue;
        if (line.rfind("item:", 0) == 0) {
            std::stringstream ss(line.substr(5));
            std::string lname, iname, sqty, scost;
            if (std::getline(ss, lname, '|') && std::getline(ss, iname, '|') &&
                std::getline(ss, sqty, '|') && std::getline(ss, scost, '|')) {
                loaded_items[lname].push_back(
                    {iname, std::max(1, std::stoi(sqty)), std::max(0, std::stoi(scost))});
            }
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "hero") cfg.hero = v;
        else if (k == "backup_hero") cfg.backup_hero = v;
        else if (k == "active_loadout") cfg.active_loadout = v;
        else if (k == "shop_hotkey") cfg.shop_hotkey = v;
        else if (k == "auto_accept") cfg.auto_accept = (v == "1");
        else if (k == "auto_pick") cfg.auto_pick = (v == "1");
        else if (k == "auto_buy") cfg.auto_buy = (v == "1");
        else if (k == "dry_run") cfg.dry_run = (v == "1");
        else if (k == "poll_ms") cfg.poll_ms = std::max(50, std::stoi(v));
        else if (k == "pick_delay_ms") cfg.pick_delay_ms = std::max(200, std::stoi(v));
        else if (k == "buy_delay_ms") cfg.buy_delay_ms = std::max(200, std::stoi(v));
        else if (k.rfind("coord:", 0) == 0) {
            auto comma = v.find(',');
            if (comma != std::string::npos) {
                cfg.coords[k.substr(6)] = {
                    std::stod(v.substr(0, comma)),
                    std::stod(v.substr(comma + 1))
                };
            }
        }
    }
    for (auto& [lname, items] : loaded_items) {
        cfg.loadouts[lname] = std::move(items);
    }
}

// ---------------------------------------------------------------------------
// Native OS Input & Screen Sampling Layer
// ---------------------------------------------------------------------------
static std::pair<int, int> get_screen_size() {
#ifdef _WIN32
    return {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
#else
    return {1920, 1080};
#endif
}

static std::pair<int, int> to_abs(const NormCoord& c) {
    auto [w, h] = get_screen_size();
    return {static_cast<int>(std::lround(c.x * w)),
            static_cast<int>(std::lround(c.y * h))};
}

static bool failsafe_triggered() {
#ifdef _WIN32
    POINT p;
    if (GetCursorPos(&p)) {
        return p.x <= 5 && p.y <= 5;
    }
    return false;
#else
    return false;
#endif
}

static bool is_accept_green_pixel(int x, int y) {
#ifdef _WIN32
    HDC hdc = GetDC(nullptr);
    if (!hdc) return false;
    COLORREF color = GetPixel(hdc, x, y);
    ReleaseDC(nullptr, hdc);
    int r = GetRValue(color);
    int g = GetGValue(color);
    int b = GetBValue(color);
    return g > 95 && g > r + 25 && g > b + 20;
#else
    (void)x;
    (void)y;
    return false;
#endif
}

static void sleep_ms(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

static void move_and_click(int x, int y, bool right_click, bool dry_run,
                           const std::string& label) {
    if (dry_run) {
        std::cout << "  [DRY RUN] " << (right_click ? "Right-click " : "Left-click ")
                  << label << " at (" << x << ", " << y << ")\n";
        return;
    }
#ifdef _WIN32
    SetCursorPos(x, y);
    sleep_ms(20);
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dwFlags = right_click ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = right_click ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    SendInput(2, inputs, sizeof(INPUT));
#endif
    std::cout << "  [CLICK] " << (right_click ? "Right-click " : "Left-click ")
              << label << " at (" << x << ", " << y << ")\n";
}

#ifdef _WIN32
static WORD parse_vk(const std::string& key) {
    std::string k = to_lower(key);
    if (k == "f4") return VK_F4;
    if (k == "f1") return VK_F1;
    if (k == "f2") return VK_F2;
    if (k == "f3") return VK_F3;
    if (k == "f5") return VK_F5;
    if (k == "f6") return VK_F6;
    if (k == "f7") return VK_F7;
    if (k == "f8") return VK_F8;
    if (k == "esc" || k == "escape") return VK_ESCAPE;
    if (k == "backspace") return VK_BACK;
    if (k.size() == 1) return VkKeyScanA(k[0]) & 0xFF;
    return VK_F4;
}

static void send_vk(WORD vk) {
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = vk;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = vk;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

static void send_ctrl_a() {
    INPUT inputs[4] = {};
    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_CONTROL;
    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = 'A';
    inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = 'A'; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_CONTROL; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, inputs, sizeof(INPUT));
}

static void send_text_fast(const std::string& text) {
    for (char ch : text) {
        INPUT inputs[2] = {};
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wScan = static_cast<unsigned char>(ch);
        inputs[0].ki.dwFlags = KEYEVENTF_UNICODE;
        inputs[1] = inputs[0];
        inputs[1].ki.dwFlags |= KEYEVENTF_KEYUP;
        SendInput(2, inputs, sizeof(INPUT));
    }
}
#endif

static void press_key(const std::string& key, bool dry_run) {
    if (dry_run) {
        std::cout << "  [DRY RUN] Press key: " << key << "\n";
        return;
    }
#ifdef _WIN32
    send_vk(parse_vk(key));
#endif
}

static void clear_and_type(const std::string& text, bool dry_run) {
    if (dry_run) {
        std::cout << "  [DRY RUN] Type: \"" << text << "\"\n";
        return;
    }
#ifdef _WIN32
    send_ctrl_a();
    sleep_ms(20);
    send_vk(VK_BACK);
    sleep_ms(20);
    send_text_fast(text);
#endif
}

// ---------------------------------------------------------------------------
// Automation Sequence
// ---------------------------------------------------------------------------
static bool run_sequence(const Config& cfg, bool do_accept, bool do_pick, bool do_buy) {
    std::cout << "\n=== Running Auto-Prep (" << (cfg.dry_run ? "DRY RUN" : "LIVE")
              << ") | Hero: " << cfg.hero << " | Loadout: " << cfg.active_loadout
              << " ===\n";
    if (failsafe_triggered()) {
        std::cout << "[ABORT] Mouse is in top-left fail-safe corner.\n";
        return false;
    }

    if (do_accept) {
        auto [ax, ay] = to_abs(cfg.coords.at("accept_button"));
        std::cout << "[1/3] Watching for Accept popup at (" << ax << ", " << ay
                  << ") every " << cfg.poll_ms << " ms...\n";
        while (true) {
            if (failsafe_triggered()) {
                std::cout << "[ABORT] Fail-safe triggered.\n";
                return false;
            }
            if (cfg.dry_run || is_accept_green_pixel(ax, ay)) {
                move_and_click(ax, ay, false, cfg.dry_run, "Accept Match");
                break;
            }
            sleep_ms(cfg.poll_ms);
        }
    }

    if (do_pick) {
        auto [hx, hy] = to_abs(cfg.coords.at("hero_card"));
        auto [lx, ly] = to_abs(cfg.coords.at("lock_in_button"));
        std::cout << "[2/3] Waiting " << cfg.pick_delay_ms
                  << " ms for hero selection screen...\n";
        sleep_ms(cfg.dry_run ? 150 : cfg.pick_delay_ms);
        if (failsafe_triggered()) return false;

        move_and_click(hx, hy, false, cfg.dry_run, "Hero grid focus");
        sleep_ms(60);
        press_key("esc", cfg.dry_run);
        sleep_ms(60);
        clear_and_type(cfg.hero, cfg.dry_run);
        sleep_ms(cfg.dry_run ? 50 : 180);
        move_and_click(hx, hy, false, cfg.dry_run, "Hero card (" + cfg.hero + ")");
        sleep_ms(cfg.dry_run ? 50 : 180);
        move_and_click(lx, ly, false, cfg.dry_run, "Lock In (" + cfg.hero + ")");
    }

    if (do_buy) {
        auto it = cfg.loadouts.find(cfg.active_loadout);
        if (it == cfg.loadouts.end() || it->second.empty()) {
            std::cout << "[3/3] Active loadout is empty — skipping buy.\n";
            return true;
        }
        int total = loadout_cost(it->second);
        std::cout << "[3/3] Buying '" << cfg.active_loadout << "' ("
                  << total << "g / " << STARTING_GOLD << "g)\n";
        if (total > STARTING_GOLD) {
            std::cout << "  [WARN] Exceeds 600g starting gold by "
                      << (total - STARTING_GOLD) << "g.\n";
        }
        if (do_pick) {
            sleep_ms(cfg.dry_run ? 100 : cfg.buy_delay_ms);
        }
        auto [sx, sy] = to_abs(cfg.coords.at("shop_search"));
        auto [rx, ry] = to_abs(cfg.coords.at("shop_first_result"));

        press_key(cfg.shop_hotkey, cfg.dry_run);
        sleep_ms(cfg.dry_run ? 50 : 200);
        for (const auto& entry : it->second) {
            if (failsafe_triggered()) return false;
            move_and_click(sx, sy, false, cfg.dry_run, "Shop search box");
            sleep_ms(cfg.dry_run ? 30 : 60);
            clear_and_type(entry.name, cfg.dry_run);
            sleep_ms(cfg.dry_run ? 30 : 120);
            for (int q = 0; q < entry.qty; ++q) {
                if (failsafe_triggered()) return false;
                move_and_click(rx, ry, true, cfg.dry_run,
                               "Buy " + entry.name + " (" + std::to_string(q + 1) +
                               "/" + std::to_string(entry.qty) + ")");
                sleep_ms(cfg.dry_run ? 20 : cfg.click_delay_ms);
            }
        }
        press_key(cfg.shop_hotkey, cfg.dry_run);
    }

    std::cout << "=== Sequence Complete ===\n";
    return true;
}

// ---------------------------------------------------------------------------
// Interactive CLI Helpers
// ---------------------------------------------------------------------------
static void print_loadout(const Config& cfg, const std::string& name) {
    auto it = cfg.loadouts.find(name);
    if (it == cfg.loadouts.end()) {
        std::cout << "Loadout not found.\n";
        return;
    }
    std::cout << "\nLoadout: " << name << "\n";
    for (size_t i = 0; i < it->second.size(); ++i) {
        const auto& e = it->second[i];
        std::cout << "  " << (i + 1) << ". " << std::left << std::setw(24) << e.name
                  << " x" << e.qty << "  (" << e.cost << "g each = "
                  << (e.qty * e.cost) << "g)\n";
    }
    int total = loadout_cost(it->second);
    std::cout << "  Total: " << total << "g / " << STARTING_GOLD << "g"
              << (total <= STARTING_GOLD ? " (OK)\n" : " (OVER BUDGET)\n");
}

static void manage_custom_loadouts(Config& cfg) {
    while (true) {
        std::cout << "\n--- Starting Item Loadouts ---\n";
        std::vector<std::string> names;
        int idx = 1;
        for (const auto& [name, items] : cfg.loadouts) {
            names.push_back(name);
            std::cout << "  " << idx++ << ". " << name
                      << (name == cfg.active_loadout ? " [ACTIVE]" : "")
                      << " (" << loadout_cost(items) << "g)\n";
        }
        std::cout << "Options: [s] Set Active  [v] View  [n] New Custom  "
                     "[a] Add Item  [r] Remove Item  [d] Delete  [b] Back\n> ";
        std::string cmd;
        std::getline(std::cin, cmd);
        cmd = to_lower(trim(cmd));
        if (cmd == "b" || cmd.empty()) break;

        if (cmd == "n") {
            std::cout << "New loadout name: ";
            std::string lname;
            std::getline(std::cin, lname);
            lname = trim(lname);
            if (!lname.empty()) {
                cfg.loadouts[lname] = {};
                cfg.active_loadout = lname;
                save_config(cfg);
                std::cout << "Created and activated '" << lname << "'.\n";
            }
        } else if (cmd == "s" || cmd == "v" || cmd == "d") {
            std::cout << "Enter loadout number: ";
            std::string sn;
            std::getline(std::cin, sn);
            int n = 0;
            try { n = std::stoi(sn); } catch (...) { continue; }
            if (n < 1 || n > static_cast<int>(names.size())) continue;
            std::string chosen = names[n - 1];
            if (cmd == "s") {
                cfg.active_loadout = chosen;
                save_config(cfg);
                std::cout << "Active loadout set to '" << chosen << "'.\n";
            } else if (cmd == "v") {
                print_loadout(cfg, chosen);
            } else if (cmd == "d") {
                if (cfg.loadouts.size() <= 1) {
                    std::cout << "Must keep at least one loadout.\n";
                } else {
                    cfg.loadouts.erase(chosen);
                    if (cfg.active_loadout == chosen) {
                        cfg.active_loadout = cfg.loadouts.begin()->first;
                    }
                    save_config(cfg);
                    std::cout << "Deleted '" << chosen << "'.\n";
                }
            }
        } else if (cmd == "a") {
            std::cout << "Item name (or press Enter to list Liquipedia catalog): ";
            std::string iname;
            std::getline(std::cin, iname);
            iname = trim(iname);
            if (iname.empty()) {
                for (const auto& [k, v] : ITEM_CATALOG) {
                    std::cout << "  " << std::left << std::setw(24) << k << v << "g\n";
                }
                continue;
            }
            int cost = 0;
            auto cat = ITEM_CATALOG.find(iname);
            if (cat != ITEM_CATALOG.end()) {
                cost = cat->second;
                std::cout << "Catalog cost: " << cost << "g\n";
            } else {
                std::cout << "Custom gold cost: ";
                std::string sc;
                std::getline(std::cin, sc);
                try { cost = std::max(0, std::stoi(sc)); } catch (...) { continue; }
            }
            std::cout << "Quantity: ";
            std::string sq;
            std::getline(std::cin, sq);
            int qty = 1;
            try { qty = std::max(1, std::stoi(sq)); } catch (...) {}
            cfg.loadouts[cfg.active_loadout].push_back({iname, qty, cost});
            save_config(cfg);
            print_loadout(cfg, cfg.active_loadout);
        } else if (cmd == "r") {
            auto& items = cfg.loadouts[cfg.active_loadout];
            print_loadout(cfg, cfg.active_loadout);
            std::cout << "Item number to remove: ";
            std::string si;
            std::getline(std::cin, si);
            int idx_rm = 0;
            try { idx_rm = std::stoi(si); } catch (...) { continue; }
            if (idx_rm >= 1 && idx_rm <= static_cast<int>(items.size())) {
                items.erase(items.begin() + (idx_rm - 1));
                save_config(cfg);
            }
        }
    }
}

static void calibrate_coords(Config& cfg) {
#ifndef _WIN32
    (void)cfg;
    std::cout << "Live mouse capture is built for Windows Win32.\n"
                 "You can edit normalized coordinates (0.0-1.0) in "
              << CONFIG_FILE << ".\n";
    return;
#else
    const std::array<std::pair<std::string, std::string>, 5> targets = {{
        {"accept_button",     "Accept Match Button"},
        {"hero_card",         "Hero Card (first filtered result)"},
        {"lock_in_button",    "Lock In Button"},
        {"shop_search",       "Shop Search Box"},
        {"shop_first_result", "First Shop Search Result"},
    }};
    auto [w, h] = get_screen_size();
    for (const auto& [key, label] : targets) {
        std::cout << "Hover over '" << label << "' — capturing in 3 seconds...\n";
        sleep_ms(3000);
        POINT p;
        if (GetCursorPos(&p)) {
            cfg.coords[key] = {static_cast<double>(p.x) / w,
                               static_cast<double>(p.y) / h};
            std::cout << "  Captured (" << p.x << ", " << p.y << ") -> normalized ("
                      << std::fixed << std::setprecision(4)
                      << cfg.coords[key].x << ", " << cfg.coords[key].y << ")\n";
        }
    }
    save_config(cfg);
    std::cout << "Saved calibrated coordinates to " << CONFIG_FILE << ".\n";
#endif
}

static void select_hero(Config& cfg) {
    std::cout << "Type hero name (or partial search): ";
    std::string q;
    std::getline(std::cin, q);
    q = trim(q);
    if (q.empty()) return;
    std::string ql = to_lower(q);
    std::vector<std::string> matches;
    for (const auto& h : HEROES) {
        if (to_lower(h).find(ql) != std::string::npos) matches.push_back(h);
    }
    if (matches.empty()) {
        std::cout << "No match in Liquipedia list; saving custom name '" << q << "'.\n";
        cfg.hero = q;
    } else if (matches.size() == 1) {
        cfg.hero = matches[0];
        std::cout << "Selected hero: " << cfg.hero << "\n";
    } else {
        for (size_t i = 0; i < matches.size(); ++i) {
            std::cout << "  " << (i + 1) << ". " << matches[i] << "\n";
        }
        std::cout << "Choose number: ";
        std::string sn;
        std::getline(std::cin, sn);
        int n = 0;
        try { n = std::stoi(sn); } catch (...) { return; }
        if (n >= 1 && n <= static_cast<int>(matches.size())) {
            cfg.hero = matches[n - 1];
            std::cout << "Selected hero: " << cfg.hero << "\n";
        }
    }
    save_config(cfg);
}

static int run_self_test(const Config& cfg) {
    std::cout << "Self-test: " << HEROES.size() << " heroes, "
              << ITEM_CATALOG.size() << " catalog items, "
              << cfg.loadouts.size() << " loadouts\n";
    for (const auto& [name, items] : cfg.loadouts) {
        int cost = loadout_cost(items);
        if (cost > STARTING_GOLD) {
            std::cerr << "FAIL: " << name << " exceeds 600g (" << cost << "g)\n";
            return 1;
        }
        std::cout << "  OK: " << name << " = " << cost << "g / " << STARTING_GOLD << "g\n";
    }
    Config dry = cfg;
    dry.dry_run = true;
    run_sequence(dry, true, true, true);
    return 0;
}

int main(int argc, char* argv[]) {
    Config cfg;
    load_config(cfg);

    if (argc > 1 && std::string(argv[1]) == "--self-test") {
        return run_self_test(cfg);
    }

    while (true) {
        auto it = cfg.loadouts.find(cfg.active_loadout);
        int active_cost = (it != cfg.loadouts.end()) ? loadout_cost(it->second) : 0;
        std::cout << "\n=============================================\n"
                  << "  Dota 2 Auto-Prep (Native C++17)\n"
                  << "=============================================\n"
                  << "  Hero:    " << cfg.hero << "\n"
                  << "  Loadout: " << cfg.active_loadout << " (" << active_cost << "g / "
                  << STARTING_GOLD << "g)\n"
                  << "  Mode:    " << (cfg.dry_run ? "DRY RUN (safe)" : "LIVE") << "\n"
                  << "  Shop Key:" << cfg.shop_hotkey << "\n"
                  << "---------------------------------------------\n"
                  << "  1. Start Full Sequence (Accept -> Pick/Lock -> Buy)\n"
                  << "  2. Test Pick & Lock Only\n"
                  << "  3. Test Buy Starting Items Only\n"
                  << "  4. Select Hero (" << HEROES.size() << " heroes)\n"
                  << "  5. Starting Items & Custom Loadout Builder\n"
                  << "  6. Toggle Dry Run / Live Mode\n"
                  << "  7. Calibrate Screen Coordinates (3s each)\n"
                  << "  0. Save & Exit\n"
                  << "> ";
        std::string choice;
        std::getline(std::cin, choice);
        choice = trim(choice);
        if (choice == "1") run_sequence(cfg, cfg.auto_accept, cfg.auto_pick, cfg.auto_buy);
        else if (choice == "2") run_sequence(cfg, false, true, false);
        else if (choice == "3") run_sequence(cfg, false, false, true);
        else if (choice == "4") select_hero(cfg);
        else if (choice == "5") manage_custom_loadouts(cfg);
        else if (choice == "6") {
            cfg.dry_run = !cfg.dry_run;
            save_config(cfg);
            std::cout << "Mode is now: " << (cfg.dry_run ? "DRY RUN" : "LIVE") << "\n";
        } else if (choice == "7") calibrate_coords(cfg);
        else if (choice == "0" || choice == "q") {
            save_config(cfg);
            break;
        }
    }
    return 0;
}