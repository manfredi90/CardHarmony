// Fs implementation on top of stdio, for running the core on a PC.
#pragma once
#include <dirent.h>
#include <sys/stat.h>
#include <cstdio>
#include "../src/core/Fs.h"

namespace ch {

class StdioReader : public Reader {
public:
    explicit StdioReader(FILE* f) : f_(f) {}
    ~StdioReader() override { fclose(f_); }
    size_t read(uint8_t* buf, size_t len) override { return fread(buf, 1, len, f_); }
    bool seek(uint32_t pos) override { return fseek(f_, pos, SEEK_SET) == 0; }
    uint32_t pos() override { return (uint32_t)ftell(f_); }
    uint32_t size() override {
        long p = ftell(f_);
        fseek(f_, 0, SEEK_END);
        long s = ftell(f_);
        fseek(f_, p, SEEK_SET);
        return (uint32_t)s;
    }

private:
    FILE* f_;
};

class HostFs : public Fs {
public:
    explicit HostFs(const std::string& base) : base_(base) {}
    std::unique_ptr<Reader> open(const std::string& path) override {
        FILE* f = fopen((base_ + path).c_str(), "rb");
        if (!f) return nullptr;
        return std::unique_ptr<Reader>(new StdioReader(f));
    }
    bool exists(const std::string& path) override {
        struct stat st;
        return stat((base_ + path).c_str(), &st) == 0;
    }
    bool list(const std::string& dir, std::vector<DirEntry>& out) override {
        out.clear();
        DIR* d = opendir((base_ + dir).c_str());
        if (!d) return false;
        while (auto e = readdir(d)) {
            std::string n = e->d_name;
            if (n == "." || n == "..") continue;
            out.push_back({n, e->d_type == DT_DIR});
        }
        closedir(d);
        return true;
    }
    bool writeFile(const std::string& path, const std::string& data) override {
        FILE* f = fopen((base_ + path).c_str(), "wb");
        if (!f) return false;
        fwrite(data.data(), 1, data.size(), f);
        fclose(f);
        return true;
    }
    bool remove(const std::string& path) override { return ::remove((base_ + path).c_str()) == 0; }
    bool mkdirs(const std::string& path) override {
        std::string p;
        for (auto& part : split(path, '/')) {
            if (part.empty()) continue;
            p += "/" + part;
            mkdir((base_ + p).c_str(), 0755);
        }
        return true;
    }

private:
    std::string base_;
};

}  // namespace ch
