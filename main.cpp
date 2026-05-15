#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <set>
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <thread>
#include <mutex>
#include <atomic>
#include <cstdlib>
#include <cstring>

#ifdef USE_HTTPLIB
#include "httplib.h"
#endif

namespace fs = std::filesystem;

const std::set<std::string> image_exts = {".jpg", ".jpeg", ".png", ".gif", ".bmp", ".tiff", ".webp"};
const std::set<std::string> audio_exts = {".mp3", ".wav", ".ogg", ".flac", ".aac", ".wma"};
const std::set<std::string> video_exts = {".mp4", ".avi", ".mkv", ".mov", ".wmv", ".flv", ".mpg", ".mpeg", ".webm"};

std::mutex state_mutex;
std::string current_json;

std::atomic<bool> stop_server{false};

void scan_directory(const fs::path& root, std::set<std::string>& images,
                    std::set<std::string>& audio, std::set<std::string>& video) {
    if (!fs::exists(root) || !fs::is_directory(root))
        return;

    for (const auto& entry : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied)) {
        if (entry.is_regular_file()) {
            fs::path p = entry.path();
            if (p.filename().string()[0] == '.')
                continue;

            std::string ext = p.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            std::string fname = p.filename().string();

            if (image_exts.find(ext) != image_exts.end()) {
                images.insert(fname);
            } else if (audio_exts.find(ext) != audio_exts.end()) {
                audio.insert(fname);
            } else if (video_exts.find(ext) != video_exts.end()) {
                video.insert(fname);
            }
        }
    }
}

std::string build_json(const std::set<std::string>& images,
                       const std::set<std::string>& audio,
                       const std::set<std::string>& video) {
    auto quote = [](const std::string& s) -> std::string {
        std::string escaped;
        escaped.reserve(s.size() + 2);
        for (char c : s) {
            if (c == '"' || c == '\\')
                escaped += '\\';
            escaped += c;
        }
        return escaped;
    };

    std::string json = "{";
    auto add_category = [&](const std::string& key, const std::set<std::string>& items) {
        json += "\"" + key + "\":[";
        bool first = true;
        for (const auto& item : items) {
            if (!first) json += ",";
            json += "\"" + quote(item) + "\"";
            first = false;
        }
        json += "]";
    };

    add_category("audio", audio);
    json += ",";
    add_category("video", video);
    json += ",";
    add_category("images", images);
    json += "}";
    return json;
}

void scanner_loop(const fs::path& scan_path, std::chrono::seconds interval, bool write_file, const fs::path& output_file) {
    while (!stop_server.load(std::memory_order_relaxed)) {
        std::set<std::string> imgs, aud, vid;
        scan_directory(scan_path, imgs, aud, vid);
        std::string json = build_json(imgs, aud, vid);

        {
            std::lock_guard<std::mutex> lock(state_mutex);
            current_json = json;
        }

        if (write_file) {
            std::ofstream out(output_file);
            if (out) {
                out << json << std::endl;
            } else {
                std::cerr << "Не удалось записать файл " << output_file << std::endl;
            }
        }

        auto start = std::chrono::steady_clock::now();
        while (!stop_server.load(std::memory_order_relaxed)) {
            auto now = std::chrono::steady_clock::now();
            if (now - start >= interval)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

void print_usage(const char* prog) {
    std::cout << "Использование: " << prog << " [опции]\n"
              << "  --path <путь>     Каталог для сканирования (по умолчанию $HOME)\n"
              << "  --interval <сек>  Периодичность обновления (по умолчанию 60)\n"
              << "  --http            Запустить HTTP-сервер на порту 1234\n"
              << "  --port <порт>     Порт HTTP-сервера (только с --http, по умолчанию 1234)\n"
              << "  --no-file         Не записывать .media_files на диск (только с --http)\n"
              << "  --help            Эта справка\n";
}

int main(int argc, char* argv[]) {

    fs::path scan_dir;
    const char* home = std::getenv("HOME");
    if (home)
        scan_dir = home;
    else
        scan_dir = fs::current_path();

    int interval_sec = 60;
    bool use_http = false;
    int http_port = 1234;
    bool write_file = true; 
    fs::path output_file;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--path" && i + 1 < argc) {
            scan_dir = argv[++i];
        } else if (arg == "--interval" && i + 1 < argc) {
            interval_sec = std::stoi(argv[++i]);
            if (interval_sec <= 0) {
                std::cerr << "Интервал должен быть положительным числом.\n";
                return 1;
            }
        } else if (arg == "--http") {
            use_http = true;
        } else if (arg == "--port" && i + 1 < argc) {
            http_port = std::stoi(argv[++i]);
        } else if (arg == "--no-file") {
            write_file = false;
        } else if (arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "Неизвестный параметр: " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    if (use_http && write_file) {
        bool explicit_write = false;
    }
    bool explicit_write_file = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--write-file") {
            explicit_write_file = true;
        }
    }

    if (use_http && !explicit_write_file) {
        write_file = false;
    }

    if (write_file) {
        output_file = scan_dir / ".media_files";
    }

    stop_server = false;
    std::thread scanner(scanner_loop, scan_dir, std::chrono::seconds(interval_sec), write_file, output_file);

    if (use_http) {
#ifdef USE_HTTPLIB
        httplib::Server svr;

        svr.Get("/media_files", [](const httplib::Request&, httplib::Response& res) {
            std::lock_guard<std::mutex> lock(state_mutex);
            res.set_content(current_json, "application/json");
        });

        std::cout << "HTTP-сервер запущен на http://localhost:" << http_port << "/media_files\n";
        svr.listen("0.0.0.0", http_port);
        stop_server = true;
        scanner.join();
#else
        std::cerr << "HTTP-сервер не поддерживается (собран без httplib).\n";
        stop_server = true;
        scanner.join();
        return 1;
#endif
    } else {
        std::cout << "Сканирование " << scan_dir << " каждые " << interval_sec << " сек. "
                  << (write_file ? "Результат в " + output_file.string() : "Запись файла отключена.") << "\n";
        std::cout << "Нажмите Ctrl+C для выхода.\n";

        while (!stop_server.load()) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        scanner.join();
    }

    return 0;
}