// vpk.hpp - Lector de archivos VPK (versiones 1 y 2), C++17, solo un header.
// Pensado para compilar igual en PC y en Android (NDK). Sin dependencias.
//
// Formato: https://developer.valvesoftware.com/wiki/VPK_(file_format)
// Este código lee los datos del juego que el usuario ya tiene instalado.
// No incluye ni distribuye ningún archivo de Valve.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace vpk {

struct Entry {
    uint32_t crc = 0;
    uint16_t preloadBytes = 0;
    uint16_t archiveIndex = 0;  // 0x7FFF = los datos van dentro del _dir.vpk
    uint32_t offset = 0;
    uint32_t length = 0;
    size_t   preloadPos = 0;    // posición del preload dentro del árbol en memoria
};

inline uint32_t crc32(const uint8_t* data, size_t n, uint32_t crc = 0) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

class Archive {
public:
    static constexpr uint32_t kSignature = 0x55AA1234;
    static constexpr uint16_t kInDirArchive = 0x7FFF;

    // Abre el índice (ej. ".../pak01_dir.vpk"). Devuelve false y llena err si falla.
    bool open(const std::string& dirPath, std::string* err = nullptr) {
        auto fail = [&](const char* m) { if (err) *err = m; return false; };

        std::ifstream f(dirPath, std::ios::binary);
        if (!f) return fail("no se pudo abrir el archivo");

        uint32_t h[3];
        if (!f.read(reinterpret_cast<char*>(h), 12)) return fail("cabecera incompleta");
        if (h[0] != kSignature) return fail("firma VPK invalida");
        version_ = h[1];
        uint32_t treeSize = h[2];

        if (version_ == 1) headerSize_ = 12;
        else if (version_ == 2) {
            uint32_t extra[4];
            if (!f.read(reinterpret_cast<char*>(extra), 16)) return fail("cabecera v2 incompleta");
            headerSize_ = 28;
        } else return fail("version de VPK no soportada");

        tree_.resize(treeSize);
        if (!f.read(reinterpret_cast<char*>(tree_.data()), treeSize)) return fail("arbol incompleto");

        dirPath_ = dirPath;
        dataStart_ = headerSize_ + treeSize;
        const std::string suffix = "_dir.vpk";
        basePath_ = (dirPath.size() > suffix.size() &&
                     dirPath.compare(dirPath.size() - suffix.size(), suffix.size(), suffix) == 0)
                        ? dirPath.substr(0, dirPath.size() - suffix.size())
                        : std::string();

        return parseTree(err);
    }

    size_t count() const { return entries_.size(); }
    const std::unordered_map<std::string, Entry>& entries() const { return entries_; }

    bool exists(const std::string& path) const { return entries_.count(normalize(path)) != 0; }

    // Lee un archivo completo (preload + datos). Si verify=true comprueba el CRC32.
    bool read(const std::string& path, std::vector<uint8_t>& out,
              bool verify = false, std::string* err = nullptr) const {
        auto fail = [&](const char* m) { if (err) *err = m; return false; };

        auto it = entries_.find(normalize(path));
        if (it == entries_.end()) return fail("archivo no encontrado en el VPK");
        const Entry& e = it->second;

        out.assign(size_t(e.preloadBytes) + e.length, 0);
        if (e.preloadBytes)
            std::memcpy(out.data(), tree_.data() + e.preloadPos, e.preloadBytes);

        if (e.length) {
            std::string file;
            uint64_t pos;
            if (e.archiveIndex == kInDirArchive) {
                file = dirPath_;
                pos = uint64_t(dataStart_) + e.offset;
            } else {
                if (basePath_.empty()) return fail("el nombre no termina en _dir.vpk");
                char num[16];
                std::snprintf(num, sizeof num, "_%03u.vpk", unsigned(e.archiveIndex));
                file = basePath_ + num;
                pos = e.offset;
            }
            std::ifstream f(file, std::ios::binary);
            if (!f) return fail("no se pudo abrir el archivo de datos");
            f.seekg(std::streamoff(pos));
            if (!f.read(reinterpret_cast<char*>(out.data() + e.preloadBytes), e.length))
                return fail("lectura incompleta");
        }

        if (verify && crc32(out.data(), out.size()) != e.crc) return fail("CRC no coincide");
        return true;
    }

    // minusculas y '/' como separador, igual que usa el motor
    static std::string normalize(std::string p) {
        for (char& c : p) {
            if (c == '\\') c = '/';
            else c = char(std::tolower(static_cast<unsigned char>(c)));
        }
        return p;
    }

private:
    bool parseTree(std::string* err) {
        auto fail = [&](const char* m) { if (err) *err = m; return false; };
        size_t p = 0;
        const size_t n = tree_.size();

        // lee un string terminado en 0; false si se sale del buffer
        auto readStr = [&](std::string& s) {
            size_t e = p;
            while (e < n && tree_[e] != 0) ++e;
            if (e >= n) return false;
            s.assign(reinterpret_cast<const char*>(tree_.data() + p), e - p);
            p = e + 1;
            return true;
        };

        std::string ext, dir, name;
        while (true) {
            if (!readStr(ext)) return fail("arbol corrupto (extension)");
            if (ext.empty()) break;
            while (true) {
                if (!readStr(dir)) return fail("arbol corrupto (ruta)");
                if (dir.empty()) break;
                while (true) {
                    if (!readStr(name)) return fail("arbol corrupto (nombre)");
                    if (name.empty()) break;
                    if (p + 18 > n) return fail("arbol corrupto (entrada)");

                    Entry e;
                    uint16_t term;
                    std::memcpy(&e.crc, &tree_[p], 4);
                    std::memcpy(&e.preloadBytes, &tree_[p + 4], 2);
                    std::memcpy(&e.archiveIndex, &tree_[p + 6], 2);
                    std::memcpy(&e.offset, &tree_[p + 8], 4);
                    std::memcpy(&e.length, &tree_[p + 12], 4);
                    std::memcpy(&term, &tree_[p + 16], 2);
                    p += 18;
                    if (term != 0xFFFF) return fail("terminador de entrada invalido");
                    e.preloadPos = p;
                    if (p + e.preloadBytes > n) return fail("preload fuera de rango");
                    p += e.preloadBytes;

                    // un solo espacio significa "vacio"
                    std::string fe = (ext == " ") ? "" : ext;
                    std::string fd = (dir == " ") ? "" : dir;
                    std::string fn = (name == " ") ? "" : name;
                    std::string full = fd.empty() ? "" : fd + "/";
                    full += fn;
                    if (!fe.empty()) full += "." + fe;
                    entries_[normalize(full)] = e;
                }
            }
        }
        return true;
    }

    std::string dirPath_, basePath_;
    uint32_t version_ = 0;
    uint32_t headerSize_ = 0;
    uint64_t dataStart_ = 0;
    std::vector<uint8_t> tree_;
    std::unordered_map<std::string, Entry> entries_;
};

}  // namespace vpk
