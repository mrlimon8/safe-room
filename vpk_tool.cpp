// vpk_tool.cpp - CLI de prueba para vpk.hpp
//
// Compilar:  g++ -std=c++17 -O2 vpk_tool.cpp -o vpk_tool
//
// Uso:
//   vpk_tool list    <pakXX_dir.vpk> [filtro]      lista archivos (filtro = texto contenido en la ruta)
//   vpk_tool extract <pakXX_dir.vpk> <ruta> <out>  extrae un archivo
//   vpk_tool check   <pakXX_dir.vpk> <ruta>        verifica el CRC32 de un archivo
#include <cstdio>
#include <fstream>
#include <string>

#include "vpk.hpp"

static int usage() {
    std::puts("uso:\n"
              "  vpk_tool list    <dir.vpk> [filtro]\n"
              "  vpk_tool extract <dir.vpk> <ruta> <salida>\n"
              "  vpk_tool check   <dir.vpk> <ruta>");
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string cmd = argv[1];

    vpk::Archive ar;
    std::string err;
    if (!ar.open(argv[2], &err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 2;
    }

    if (cmd == "list") {
        const std::string filter = argc > 3 ? vpk::Archive::normalize(argv[3]) : "";
        size_t shown = 0;
        for (const auto& kv : ar.entries()) {
            if (filter.empty() || kv.first.find(filter) != std::string::npos) {
                std::printf("%s  (%u bytes)\n", kv.first.c_str(),
                            kv.second.length + kv.second.preloadBytes);
                ++shown;
            }
        }
        std::fprintf(stderr, "%zu de %zu archivos\n", shown, ar.count());
        return 0;
    }

    if (cmd == "extract" && argc >= 5) {
        std::vector<uint8_t> data;
        if (!ar.read(argv[3], data, true, &err)) {
            std::fprintf(stderr, "error: %s\n", err.c_str());
            return 3;
        }
        std::ofstream out(argv[4], std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        std::fprintf(stderr, "ok: %zu bytes -> %s\n", data.size(), argv[4]);
        return 0;
    }

    if (cmd == "check" && argc >= 4) {
        std::vector<uint8_t> data;
        if (!ar.read(argv[3], data, true, &err)) {
            std::fprintf(stderr, "FALLO: %s\n", err.c_str());
            return 3;
        }
        std::puts("CRC correcto");
        return 0;
    }

    return usage();
}
