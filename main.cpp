#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

struct BackBuffer {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
    BITMAPINFO bmi = {};
};

struct Lump {
    int32_t offset = 0;
    int32_t size = 0;
    char name[8] = {};
};

struct Vertex {
    float x = 0.0f;
    float y = 0.0f;
};

struct Linedef {
    int16_t v1 = 0;
    int16_t v2 = 0;
    int16_t flags = 0;
    int16_t special = 0;
    int16_t tag = 0;
    int16_t right = -1;
    int16_t left = -1;
};

struct Sidedef {
    int16_t xoff = 0;
    int16_t yoff = 0;
    std::string upper;
    std::string lower;
    std::string middle;
    int16_t sector = 0;
};

struct Sector {
    int16_t floor = 0;
    int16_t ceil = 0;
    std::string floorTex;
    std::string ceilTex;
    int16_t light = 0;
    int16_t special = 0;
    int16_t tag = 0;
};

struct Texture {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
};

struct Patch {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;
};

struct RayHit {
    float x = 0.0f;
    float y = 0.0f;
};

struct RayIntersection {
    float dist = 0.0f;
    int lineIndex = -1;
    int sideIndex = -1;
    float u = 0.0f;
};

struct Player {
    float x = 0.0f;
    float y = 0.0f;
    float angle = 0.0f;
    float z = 32.0f;
    float pitch = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
};

struct DoorState {
    bool active = false;
    bool opening = false;
    float closedCeil = 0.0f;
    float openCeil = 0.0f;
};

static HWND gHwnd = NULL;
static BackBuffer gBackBuffer;
static bool gKeys[256] = {};
static bool gRunning = true;

static std::vector<uint8_t> gWadData;
static std::vector<Lump> gLumps;
static std::vector<Vertex> gVertices;
static std::vector<Linedef> gLinedefs;
static std::vector<Sidedef> gSidedefs;
static std::vector<Sector> gSectors;
static std::vector<std::string> gPatchNames;
static std::unordered_map<std::string, Texture> gTextures;
static std::unordered_map<std::string, Texture> gFlats;
static std::unordered_map<std::string, bool> gTextureMasked;
static Player gPlayer;
static std::vector<std::string> gOverlayLines;
static bool gHasPlayerStart = false;
static bool gShowMap = false;
static std::vector<RayHit> gRayHits;
static Patch gGunPatch;
static bool gGunLoaded = false;
static std::vector<std::vector<int>> gSectorLines;
static int gPlayerSector = -1;
static size_t gOverlayBaseCount = 0;
static std::string gPortalDebug;
static bool gDebugSingleSector = false;
static bool gEnableOverlay = false;
static float gRenderScale = 0.5f;
static int gRayStride = 2;
static float gMouseSensitivity = 0.0025f;
static float gMousePitchSensitivity = 0.0020f;
static float gMaxPitch = 0.5f;
static POINT gMouseCenter = {};
static float gMouseDeltaX = 0.0f;
static float gMouseDeltaY = 0.0f;
static float gTargetFrame = 1.0f / 120.0f;
static std::vector<float> gWallDepth;
static std::vector<float> gFlatDepth;
static std::vector<DoorState> gDoorStates;
static int gDoorHeightLimit = 64;

static uint8_t gPalette[256 * 3] = {};

static int32_t ReadInt32(const uint8_t* data) {
    return static_cast<int32_t>(data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24));
}

static int16_t ReadInt16(const uint8_t* data) {
    return static_cast<int16_t>(data[0] | (data[1] << 8));
}

static std::string LumpName(const char name[8]) {
    std::string out(name, name + 8);
    size_t end = out.find('\0');
    if (end != std::string::npos) {
        out.resize(end);
    }
    return out;
}

static std::string UpperName(const std::string& name) {
    std::string out = name;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

static std::string ReadName8(const uint8_t* p) {
    std::string name(reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(p) + 8);
    size_t end = name.find('\0');
    if (end != std::string::npos) name.resize(end);
    return UpperName(name);
}

static int FindLumpIndex(const std::string& name, int startIndex = 0) {
    std::string needle = UpperName(name);
    for (int i = startIndex; i < static_cast<int>(gLumps.size()); ++i) {
        if (UpperName(LumpName(gLumps[i].name)) == needle) {
            return i;
        }
    }
    return -1;
}

static bool LoadFile(const std::string& path, std::vector<uint8_t>& outData) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    std::streamsize size = file.tellg();
    if (size <= 0) return false;
    outData.resize(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(reinterpret_cast<char*>(outData.data()), size));
}

static void ResizeBackBuffer(int width, int height) {
    gBackBuffer.width = std::max(1, width);
    gBackBuffer.height = std::max(1, height);
    gBackBuffer.pixels.assign(static_cast<size_t>(gBackBuffer.width) * gBackBuffer.height, 0);
    gWallDepth.assign(static_cast<size_t>(gBackBuffer.width) * gBackBuffer.height, 1e9f);
    gFlatDepth.assign(static_cast<size_t>(gBackBuffer.width) * gBackBuffer.height, 1e9f);

    gBackBuffer.bmi = {};
    gBackBuffer.bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    gBackBuffer.bmi.bmiHeader.biWidth = gBackBuffer.width;
    gBackBuffer.bmi.bmiHeader.biHeight = -gBackBuffer.height;
    gBackBuffer.bmi.bmiHeader.biPlanes = 1;
    gBackBuffer.bmi.bmiHeader.biBitCount = 32;
    gBackBuffer.bmi.bmiHeader.biCompression = BI_RGB;
}

static void PresentBackBuffer() {
    HDC hdc = GetDC(gHwnd);
    RECT rect = {};
    GetClientRect(gHwnd, &rect);
    int winW = std::max(1, static_cast<int>(rect.right - rect.left));
    int winH = std::max(1, static_cast<int>(rect.bottom - rect.top));
    StretchDIBits(
        hdc,
        0,
        0,
        winW,
        winH,
        0,
        0,
        gBackBuffer.width,
        gBackBuffer.height,
        gBackBuffer.pixels.data(),
        &gBackBuffer.bmi,
        DIB_RGB_COLORS,
        SRCCOPY
    );
    if (gEnableOverlay && !gOverlayLines.empty()) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 255, 0));
        int y = 8;
        for (const auto& line : gOverlayLines) {
            TextOutA(hdc, 8, y, line.c_str(), static_cast<int>(line.size()));
            y += 16;
        }
    }
    ReleaseDC(gHwnd, hdc);
}

static uint32_t PaletteColor(uint8_t index) {
    size_t base = static_cast<size_t>(index) * 3;
    uint8_t r = gPalette[base];
    uint8_t g = gPalette[base + 1];
    uint8_t b = gPalette[base + 2];
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static Patch DecodePatch(const uint8_t* data, size_t size) {
    Patch patch;
    if (size < 8) return patch;
    patch.width = ReadInt16(data);
    patch.height = ReadInt16(data + 2);
    if (patch.width <= 0 || patch.height <= 0) return patch;

    patch.pixels.assign(static_cast<size_t>(patch.width) * patch.height, 0);
    const uint8_t* columnofs = data + 8;
    if (size < 8 + static_cast<size_t>(patch.width) * 4) return patch;

    for (int x = 0; x < patch.width; ++x) {
        int32_t colOffset = ReadInt32(columnofs + x * 4);
        if (colOffset < 0 || static_cast<size_t>(colOffset) >= size) continue;
        const uint8_t* p = data + colOffset;
        while (p < data + size) {
            uint8_t top = *p++;
            if (top == 0xFF) break;
            if (p >= data + size) break;
            uint8_t len = *p++;
            if (p >= data + size) break;
            p++; // unused byte
            for (uint8_t i = 0; i < len; ++i) {
                if (p + i >= data + size) break;
                int y = static_cast<int>(top) + i;
                if (y >= 0 && y < patch.height) {
                    uint8_t colorIndex = p[i];
                    patch.pixels[static_cast<size_t>(y) * patch.width + x] = PaletteColor(colorIndex);
                }
            }
            p += len;
            if (p >= data + size) break;
            p++; // unused byte
        }
    }

    return patch;
}

static Texture DecodeFlat(const uint8_t* data, size_t size) {
    Texture flat;
    if (size < 64 * 64) return flat;
    flat.width = 64;
    flat.height = 64;
    flat.pixels.assign(64 * 64, 0);
    for (int i = 0; i < 64 * 64; ++i) {
        flat.pixels[static_cast<size_t>(i)] = PaletteColor(data[i]);
    }
    return flat;
}

static bool LoadPatchByName(const std::string& name, Patch& outPatch) {
    int lumpIndex = FindLumpIndex(name);
    if (lumpIndex < 0) return false;
    const Lump& lump = gLumps[lumpIndex];
    Patch patch = DecodePatch(gWadData.data() + lump.offset, static_cast<size_t>(lump.size));
    if (patch.width <= 0 || patch.height <= 0) return false;
    outPatch = std::move(patch);
    return true;
}

static bool LoadGunPatch() {
    const char* candidates[] = { "PISGA0", "PISGA1", "SHTGA0", "SHTGA1", "PLASGA0", "BFGGA0" };
    for (const char* name : candidates) {
        if (LoadPatchByName(name, gGunPatch)) return true;
    }
    return false;
}

static void BlitPatchToBackBuffer(const Patch& patch, int dstX, int dstY, float scale) {
    if (scale <= 0.0f) return;
    int outW = static_cast<int>(std::round(patch.width * scale));
    int outH = static_cast<int>(std::round(patch.height * scale));
    if (outW <= 0 || outH <= 0) return;
    float invScale = 1.0f / scale;
    for (int y = 0; y < outH; ++y) {
        int srcY = std::clamp(static_cast<int>(y * invScale), 0, patch.height - 1);
        int dstYPos = dstY + y;
        if (dstYPos < 0 || dstYPos >= gBackBuffer.height) continue;
        for (int x = 0; x < outW; ++x) {
            int srcX = std::clamp(static_cast<int>(x * invScale), 0, patch.width - 1);
            int dstXPos = dstX + x;
            if (dstXPos < 0 || dstXPos >= gBackBuffer.width) continue;
            uint32_t color = patch.pixels[static_cast<size_t>(srcY) * patch.width + srcX];
            if ((color & 0xFF000000u) == 0) continue;
            gBackBuffer.pixels[static_cast<size_t>(dstYPos) * gBackBuffer.width + dstXPos] = color;
        }
    }
}

static void BlitPatch(const Patch& patch, Texture& texture, int originX, int originY) {
    for (int y = 0; y < patch.height; ++y) {
        for (int x = 0; x < patch.width; ++x) {
            uint32_t color = patch.pixels[static_cast<size_t>(y) * patch.width + x];
            if ((color & 0xFF000000u) == 0) continue;
            int dstX = originX + x;
            int dstY = originY + y;
            if (dstX < 0 || dstX >= texture.width || dstY < 0 || dstY >= texture.height) continue;
            texture.pixels[static_cast<size_t>(dstY) * texture.width + dstX] = color;
        }
    }
}

static bool LoadWad(const std::string& path) {
    if (!LoadFile(path, gWadData)) return false;
    if (gWadData.size() < 12) return false;

    int32_t numLumps = ReadInt32(gWadData.data() + 4);
    int32_t dirOffset = ReadInt32(gWadData.data() + 8);
    if (numLumps <= 0 || dirOffset <= 0) return false;
    if (static_cast<size_t>(dirOffset) + static_cast<size_t>(numLumps) * 16 > gWadData.size()) return false;

    gLumps.clear();
    gLumps.reserve(numLumps);
    const uint8_t* dir = gWadData.data() + dirOffset;
    for (int i = 0; i < numLumps; ++i) {
        Lump lump;
        lump.offset = ReadInt32(dir + i * 16);
        lump.size = ReadInt32(dir + i * 16 + 4);
        std::memcpy(lump.name, dir + i * 16 + 8, 8);
        gLumps.push_back(lump);
    }

    int playpalIndex = FindLumpIndex("PLAYPAL");
    if (playpalIndex < 0) return false;
    const Lump& playpal = gLumps[playpalIndex];
    if (playpal.size < 256 * 3) return false;
    std::memcpy(gPalette, gWadData.data() + playpal.offset, 256 * 3);

    return true;
}

static void LoadMapLumps(const std::string& mapName) {
    int mapIndex = FindLumpIndex(mapName);
    if (mapIndex < 0) return;

    gHasPlayerStart = false;
    gPlayerSector = -1;

    auto loadVertices = [&](int lumpIndex) {
        const Lump& lump = gLumps[lumpIndex];
        int count = lump.size / 4;
        gVertices.clear();
        gVertices.reserve(count);
        const uint8_t* data = gWadData.data() + lump.offset;
        for (int i = 0; i < count; ++i) {
            int16_t x = ReadInt16(data + i * 4);
            int16_t y = ReadInt16(data + i * 4 + 2);
            gVertices.push_back({ static_cast<float>(x), static_cast<float>(y) });
        }
    };

    auto loadLinedefs = [&](int lumpIndex) {
        const Lump& lump = gLumps[lumpIndex];
        int count = lump.size / 14;
        gLinedefs.clear();
        gLinedefs.reserve(count);
        const uint8_t* data = gWadData.data() + lump.offset;
        for (int i = 0; i < count; ++i) {
            const uint8_t* p = data + i * 14;
            Linedef ld;
            ld.v1 = ReadInt16(p);
            ld.v2 = ReadInt16(p + 2);
            ld.flags = ReadInt16(p + 4);
            ld.special = ReadInt16(p + 6);
            ld.tag = ReadInt16(p + 8);
            ld.right = ReadInt16(p + 10);
            ld.left = ReadInt16(p + 12);
            gLinedefs.push_back(ld);
        }
    };

    auto loadSidedefs = [&](int lumpIndex) {
        const Lump& lump = gLumps[lumpIndex];
        int count = lump.size / 30;
        gSidedefs.clear();
        gSidedefs.reserve(count);
        const uint8_t* data = gWadData.data() + lump.offset;
        for (int i = 0; i < count; ++i) {
            const uint8_t* p = data + i * 30;
            Sidedef sd;
            sd.xoff = ReadInt16(p);
            sd.yoff = ReadInt16(p + 2);
            sd.upper = ReadName8(p + 4);
            sd.lower = ReadName8(p + 12);
            sd.middle = ReadName8(p + 20);
            sd.sector = ReadInt16(p + 28);
            gSidedefs.push_back(sd);
        }
    };

    auto loadSectors = [&](int lumpIndex) {
        const Lump& lump = gLumps[lumpIndex];
        int count = lump.size / 26;
        gSectors.clear();
        gSectors.reserve(count);
        const uint8_t* data = gWadData.data() + lump.offset;
        for (int i = 0; i < count; ++i) {
            const uint8_t* p = data + i * 26;
            Sector sec;
            sec.floor = ReadInt16(p);
            sec.ceil = ReadInt16(p + 2);
            sec.floorTex = ReadName8(p + 4);
            sec.ceilTex = ReadName8(p + 12);
            sec.light = ReadInt16(p + 20);
            sec.special = ReadInt16(p + 22);
            sec.tag = ReadInt16(p + 24);
            gSectors.push_back(sec);
        }
    };

    auto loadThings = [&](int lumpIndex) {
        const Lump& lump = gLumps[lumpIndex];
        int count = lump.size / 10;
        const uint8_t* data = gWadData.data() + lump.offset;
        for (int i = 0; i < count; ++i) {
            const uint8_t* p = data + i * 10;
            int16_t x = ReadInt16(p);
            int16_t y = ReadInt16(p + 2);
            int16_t angle = ReadInt16(p + 4);
            int16_t type = ReadInt16(p + 6);
            if (type == 1) {
                gPlayer.x = static_cast<float>(x);
                gPlayer.y = static_cast<float>(y);
                gPlayer.angle = static_cast<float>(angle) * 3.14159265f / 180.0f;
                gHasPlayerStart = true;
                return;
            }
        }
    };

    for (int i = mapIndex + 1; i < static_cast<int>(gLumps.size()); ++i) {
        std::string name = UpperName(LumpName(gLumps[i].name));
        if (name == "THINGS") loadThings(i);
        else if (name == "LINEDEFS") loadLinedefs(i);
        else if (name == "SIDEDEFS") loadSidedefs(i);
        else if (name == "VERTEXES") loadVertices(i);
        else if (name == "SECTORS") loadSectors(i);
        else if (name.size() == 5 && name.rfind("MAP", 0) == 0) break;
        else if (name.size() == 4 && name[0] == 'E' && name[2] == 'M') break;
    }

    gSectorLines.clear();
    gSectorLines.resize(gSectors.size());
    gDoorStates.clear();
    gDoorStates.resize(gSectors.size());
    for (size_t i = 0; i < gLinedefs.size(); ++i) {
        const Linedef& line = gLinedefs[i];
        int sides[2] = { line.right, line.left };
        for (int s = 0; s < 2; ++s) {
            int sideIndex = sides[s];
            if (sideIndex < 0 || sideIndex >= static_cast<int>(gSidedefs.size())) continue;
            int sectorIndex = gSidedefs[sideIndex].sector;
            if (sectorIndex < 0 || sectorIndex >= static_cast<int>(gSectors.size())) continue;
            gSectorLines[sectorIndex].push_back(static_cast<int>(i));
        }
    }

    if (!gHasPlayerStart && !gVertices.empty()) {
        float sumX = 0.0f;
        float sumY = 0.0f;
        for (const auto& v : gVertices) {
            sumX += v.x;
            sumY += v.y;
        }
        gPlayer.x = sumX / gVertices.size();
        gPlayer.y = sumY / gVertices.size();
        gPlayer.angle = 0.0f;
        gHasPlayerStart = true;
    }
}

static void LoadPNames() {
    int pnamesIndex = FindLumpIndex("PNAMES");
    if (pnamesIndex < 0) return;
    const Lump& lump = gLumps[pnamesIndex];
    const uint8_t* data = gWadData.data() + lump.offset;
    if (lump.size < 4) return;
    int count = ReadInt32(data);
    if (count <= 0) return;
    gPatchNames.clear();
    gPatchNames.reserve(count);
    for (int i = 0; i < count; ++i) {
        gPatchNames.push_back(ReadName8(data + 4 + i * 8));
    }
}

static void LoadTexturesFromLump(const std::string& lumpName) {
    int texIndex = FindLumpIndex(lumpName);
    if (texIndex < 0) return;
    const Lump& lump = gLumps[texIndex];
    const uint8_t* data = gWadData.data() + lump.offset;
    if (lump.size < 4) return;
    int count = ReadInt32(data);
    const uint8_t* offsets = data + 4;

    for (int i = 0; i < count; ++i) {
        int32_t texOffset = ReadInt32(offsets + i * 4);
        if (texOffset < 0 || texOffset >= lump.size) continue;
        const uint8_t* p = data + texOffset;
        std::string name = ReadName8(p);
        p += 8;
        p += 4; // masked
        int16_t width = ReadInt16(p);
        int16_t height = ReadInt16(p + 2);
        p += 4;
        p += 4; // column directory
        int16_t patchCount = ReadInt16(p);
        p += 2;

        Texture tex;
        tex.width = width;
        tex.height = height;
        if (tex.width <= 0 || tex.height <= 0) continue;
        tex.pixels.assign(static_cast<size_t>(tex.width) * tex.height, 0);

        for (int j = 0; j < patchCount; ++j) {
            int16_t originX = ReadInt16(p);
            int16_t originY = ReadInt16(p + 2);
            int16_t patchIndex = ReadInt16(p + 4);
            p += 10; // skip stepdir/colormap

            if (patchIndex < 0 || patchIndex >= static_cast<int>(gPatchNames.size())) continue;
            const std::string& patchName = gPatchNames[patchIndex];
            int patchLump = FindLumpIndex(patchName);
            if (patchLump < 0) continue;
            const Lump& plump = gLumps[patchLump];
            Patch patch = DecodePatch(gWadData.data() + plump.offset, static_cast<size_t>(plump.size));
            if (patch.width <= 0 || patch.height <= 0) continue;
            BlitPatch(patch, tex, originX, originY);
        }

        bool masked = false;
        for (uint32_t color : tex.pixels) {
            if ((color & 0xFF000000u) == 0) {
                masked = true;
                break;
            }
        }
        gTextures[name] = std::move(tex);
        gTextureMasked[name] = masked;
    }
}

static void LoadTextures() {
    LoadPNames();
    gTextures.clear();
    gTextureMasked.clear();
    LoadTexturesFromLump("TEXTURE1");
    LoadTexturesFromLump("TEXTURE2");
}

static void LoadFlats() {
    gFlats.clear();
    int startIndex = FindLumpIndex("F_START");
    int endIndex = FindLumpIndex("F_END");
    if (startIndex < 0 || endIndex < 0 || endIndex <= startIndex) {
        startIndex = FindLumpIndex("FF_START");
        endIndex = FindLumpIndex("FF_END");
    }
    if (startIndex < 0 || endIndex < 0 || endIndex <= startIndex) return;

    for (int i = startIndex + 1; i < endIndex; ++i) {
        const Lump& lump = gLumps[i];
        if (lump.size < 64 * 64) continue;
        std::string name = ReadName8(reinterpret_cast<const uint8_t*>(lump.name));
        Texture flat = DecodeFlat(gWadData.data() + lump.offset, static_cast<size_t>(lump.size));
        if (flat.width == 64 && flat.height == 64) {
            gFlats[name] = std::move(flat);
        }
    }
}

static std::string FindFirstMapName() {
    for (const auto& lump : gLumps) {
        std::string name = UpperName(LumpName(lump.name));
        if (name.size() == 5 && name.rfind("MAP", 0) == 0) return name;
        if (name.size() == 4 && name[0] == 'E' && name[2] == 'M') return name;
    }
    return "";
}

static void BuildOverlay(const std::string& wadPath, const std::string& mapName) {
    gOverlayLines.clear();
    gOverlayLines.push_back("WAD: " + wadPath);
    gOverlayLines.push_back("Map: " + mapName);
    {
        std::ostringstream oss;
        oss << "Verts: " << gVertices.size()
            << " Lines: " << gLinedefs.size()
            << " Sides: " << gSidedefs.size()
            << " Sectors: " << gSectors.size();
        gOverlayLines.push_back(oss.str());
    }
    {
        std::ostringstream oss;
        oss << "Textures: " << gTextures.size();
        gOverlayLines.push_back(oss.str());
    }
    gOverlayBaseCount = gOverlayLines.size();
}

static void UpdateOverlayHeights() {
    if (!gShowMap) {
        if (gOverlayLines.size() > gOverlayBaseCount) {
            gOverlayLines.resize(gOverlayBaseCount);
        }
        return;
    }

    size_t needed = gOverlayBaseCount + (gPortalDebug.empty() ? 1 : 2);
    if (gOverlayLines.size() < needed) {
        gOverlayLines.resize(needed);
    }

    std::ostringstream oss;
    if (gPlayerSector >= 0 && gPlayerSector < static_cast<int>(gSectors.size())) {
        const Sector& sec = gSectors[gPlayerSector];
        oss << "Sector " << gPlayerSector << " Floor " << sec.floor << " Ceil " << sec.ceil;
    } else {
        oss << "Sector ? Floor ? Ceil ?";
    }
    gOverlayLines[gOverlayBaseCount] = oss.str();

    if (!gPortalDebug.empty()) {
        gOverlayLines[gOverlayBaseCount + 1] = gPortalDebug;
    }
}

static const Texture* FindTexture(const std::string& name) {
    auto it = gTextures.find(UpperName(name));
    if (it == gTextures.end()) return nullptr;
    return &it->second;
}

static const Texture* FindFlat(const std::string& name) {
    auto it = gFlats.find(UpperName(name));
    if (it == gFlats.end()) return nullptr;
    return &it->second;
}

static bool IsTextureMasked(const std::string& name) {
    auto it = gTextureMasked.find(UpperName(name));
    if (it == gTextureMasked.end()) return false;
    return it->second;
}

static uint32_t DebugLineColor(int index) {
    uint32_t x = static_cast<uint32_t>(index * 2654435761u);
    uint8_t r = static_cast<uint8_t>(80 + (x & 0x7F));
    uint8_t g = static_cast<uint8_t>(80 + ((x >> 8) & 0x7F));
    uint8_t b = static_cast<uint8_t>(80 + ((x >> 16) & 0x7F));
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static float Cross(const Vertex& a, const Vertex& b) {
    return a.x * b.y - a.y * b.x;
}

static float DistPointToSegmentSq(float px, float py, const Vertex& a, const Vertex& b) {
    float vx = b.x - a.x;
    float vy = b.y - a.y;
    float wx = px - a.x;
    float wy = py - a.y;
    float lenSq = vx * vx + vy * vy;
    float t = (lenSq > 0.0f) ? (wx * vx + wy * vy) / lenSq : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    float dx = a.x + t * vx - px;
    float dy = a.y + t * vy - py;
    return dx * dx + dy * dy;
}

static int WrapCoord(int value, int size) {
    if (size <= 0) return 0;
    int mod = value % size;
    return (mod < 0) ? (mod + size) : mod;
}

static int FindNearestSector(float x, float y) {
    if (gLinedefs.empty() || gVertices.empty() || gSidedefs.empty()) return -1;
    float bestDist = 1e30f;
    int bestSector = -1;
    for (const auto& line : gLinedefs) {
        if (line.v1 < 0 || line.v2 < 0 || line.v1 >= static_cast<int>(gVertices.size()) || line.v2 >= static_cast<int>(gVertices.size())) continue;
        const Vertex& a = gVertices[line.v1];
        const Vertex& b = gVertices[line.v2];
        float distSq = DistPointToSegmentSq(x, y, a, b);
        if (distSq < bestDist) {
            int sideIndex = (line.right >= 0) ? line.right : line.left;
            if (sideIndex >= 0 && sideIndex < static_cast<int>(gSidedefs.size())) {
                int sectorIndex = gSidedefs[sideIndex].sector;
                if (sectorIndex >= 0 && sectorIndex < static_cast<int>(gSectors.size())) {
                    bestDist = distSq;
                    bestSector = sectorIndex;
                }
            }
        }
    }
    return bestSector;
}

static bool PointInSector(int sectorIndex, float x, float y) {
    if (sectorIndex < 0 || sectorIndex >= static_cast<int>(gSectorLines.size())) return false;
    int crossings = 0;
    for (int lineIndex : gSectorLines[sectorIndex]) {
        const Linedef& line = gLinedefs[lineIndex];
        if (line.v1 < 0 || line.v2 < 0 || line.v1 >= static_cast<int>(gVertices.size()) || line.v2 >= static_cast<int>(gVertices.size())) continue;
        const Vertex& a = gVertices[line.v1];
        const Vertex& b = gVertices[line.v2];
        bool cond = (a.y > y) != (b.y > y);
        if (!cond) continue;
        float t = (y - a.y) / (b.y - a.y);
        float xInt = a.x + t * (b.x - a.x);
        if (xInt > x) crossings++;
    }
    return (crossings % 2) == 1;
}

static int FindSectorByPoint(float x, float y) {
    for (int i = 0; i < static_cast<int>(gSectors.size()); ++i) {
        if (PointInSector(i, x, y)) return i;
    }
    return -1;
}

static void RenderScene() {
    if (gBackBuffer.width <= 0 || gBackBuffer.height <= 0) return;
    int width = gBackBuffer.width;
    int height = gBackBuffer.height;

    uint32_t sky = 0xFF202040u;
    uint32_t floor = 0xFF202020u;
    for (int y = 0; y < height; ++y) {
        uint32_t color = (y < height / 2) ? sky : floor;
        uint32_t* row = gBackBuffer.pixels.data() + static_cast<size_t>(y) * width;
        std::fill(row, row + width, color);
    }

    std::fill(gWallDepth.begin(), gWallDepth.end(), 1e9f);
    std::fill(gFlatDepth.begin(), gFlatDepth.end(), 1e9f);

    if (gVertices.empty() || gLinedefs.empty() || gSidedefs.empty() || gSectors.empty()) return;

    float fov = 3.14159265f / 3.0f;
    float projPlane = (width / 2.0f) / std::tan(fov / 2.0f);
    float dirX = std::cos(gPlayer.angle);
    float dirY = std::sin(gPlayer.angle);
    float planeX = -dirY * std::tan(fov / 2.0f);
    float planeY = dirX * std::tan(fov / 2.0f);

    if (gShowMap) gRayHits.clear();
    int rayStride = std::max(1, gRayStride);
    int rayStep = std::max(1, (width / 64) * rayStride);
    float centerYBase = (height * 0.5f) + (gPlayer.pitch * (height * 0.5f));
    centerYBase = std::clamp(centerYBase, 0.0f, static_cast<float>(height - 1));

    int currentSector = gPlayerSector;
    if (currentSector < 0 || currentSector >= static_cast<int>(gSectors.size())) {
        currentSector = FindNearestSector(gPlayer.x, gPlayer.y);
    }
    int playerSectorIndex = currentSector;
    const Sector* playerSector = (currentSector >= 0 && currentSector < static_cast<int>(gSectors.size()))
        ? &gSectors[currentSector]
        : nullptr;

    struct FlatSpan {
        const Sector* sector = nullptr;
        int yStart = 0;
        int yEnd = 0;
        float minDist = 0.0f;
        float maxDist = 1e9f;
    };

    for (int x = 0; x < width; x += rayStride) {
        float sampleX = std::min(static_cast<float>(x + rayStride / 2.0f), static_cast<float>(width - 1));
        float cameraX = (2.0f * sampleX / width) - 1.0f;
        float rayDirX = dirX + planeX * cameraX;
        float rayDirY = dirY + planeY * cameraX;
        float rayLen = std::sqrt(rayDirX * rayDirX + rayDirY * rayDirY);
        if (rayLen <= 1e-6f) rayLen = 1e-6f;
        rayDirX /= rayLen;
        rayDirY /= rayLen;
        float rayCorrection = rayDirX * dirX + rayDirY * dirY;
        if (std::fabs(rayCorrection) < 1e-4f) {
            rayCorrection = (rayCorrection < 0.0f) ? -1e-4f : 1e-4f;
        }

        Vertex rayOrigin{ gPlayer.x, gPlayer.y };
        Vertex rayDir{ rayDirX, rayDirY };

        auto drawFlatsForSector = [&](const Sector& sec, int yStart, int yEnd, float minDist, float maxDist) {
            const float distEps = 0.1f;
            float centerY = centerYBase;
            float floorZ = static_cast<float>(sec.floor);
            float ceilZ = static_cast<float>(sec.ceil);
            const Texture* floorTex = FindFlat(sec.floorTex);
            const Texture* ceilTex = FindFlat(sec.ceilTex);

            int start = std::max(0, yStart);
            int end = std::min(height - 1, yEnd);
            for (int y = start; y <= end; ++y) {
                float dist = 0.0f;
                uint32_t color = 0;
                if (y >= static_cast<int>(centerY)) {
                    float denom = static_cast<float>(y) - centerY;
                    if (denom <= 0.0f) continue;
                    dist = (gPlayer.z - floorZ) * projPlane / denom;
                    if (dist <= 0.0f) continue;
                    float worldX = gPlayer.x + rayDirX * dist;
                    float worldY = gPlayer.y + rayDirY * dist;
                    int tx = static_cast<int>(std::floor(worldX)) & 63;
                    int ty = static_cast<int>(std::floor(worldY)) & 63;
                    color = floor;
                    if (floorTex && !floorTex->pixels.empty()) {
                        color = floorTex->pixels[static_cast<size_t>(ty) * 64 + tx];
                    }
                } else {
                    float denom = centerY - static_cast<float>(y);
                    if (denom <= 0.0f) continue;
                    dist = (ceilZ - gPlayer.z) * projPlane / denom;
                    if (dist <= 0.0f) continue;
                    float worldX = gPlayer.x + rayDirX * dist;
                    float worldY = gPlayer.y + rayDirY * dist;
                    int tx = static_cast<int>(std::floor(worldX)) & 63;
                    int ty = static_cast<int>(std::floor(worldY)) & 63;
                    color = sky;
                    if (ceilTex && !ceilTex->pixels.empty()) {
                        color = ceilTex->pixels[static_cast<size_t>(ty) * 64 + tx];
                    }
                }

                if (dist <= 0.0f || (dist + distEps) < minDist || (dist - distEps) > maxDist) continue;
                for (int sx = 0; sx < rayStride && x + sx < width; ++sx) {
                    size_t idx = static_cast<size_t>(y) * width + (x + sx);
                    if (dist < gWallDepth[idx] && dist < gFlatDepth[idx]) {
                        gFlatDepth[idx] = dist;
                        gBackBuffer.pixels[idx] = color;
                    }
                }
            }
        };

        std::vector<RayIntersection> hits;
        hits.reserve(32);

        for (size_t i = 0; i < gLinedefs.size(); ++i) {
            const Linedef& line = gLinedefs[i];
            if (line.v1 < 0 || line.v2 < 0 || line.v1 >= static_cast<int>(gVertices.size()) || line.v2 >= static_cast<int>(gVertices.size())) continue;
            Vertex p1 = gVertices[line.v1];
            Vertex p2 = gVertices[line.v2];
            Vertex s{ p2.x - p1.x, p2.y - p1.y };

            float rxs = Cross(rayDir, s);
            if (std::fabs(rxs) < 1e-6f) continue;
            Vertex qp{ p1.x - rayOrigin.x, p1.y - rayOrigin.y };
            float t = Cross(qp, s) / rxs;
            float u = Cross(qp, rayDir) / rxs;
            if (t <= 0.0f || u < 0.0f || u > 1.0f) continue;

            Vertex lineDir{ p2.x - p1.x, p2.y - p1.y };
            Vertex toPoint{ rayOrigin.x - p1.x, rayOrigin.y - p1.y };
            float side = Cross(lineDir, toPoint);
            int sideIndex = (side < 0.0f) ? line.right : line.left;
            if (sideIndex < 0) {
                sideIndex = (side < 0.0f) ? line.left : line.right;
            }
            if (sideIndex < 0) continue;

            hits.push_back({ t, static_cast<int>(i), sideIndex, u });
        }

        if (hits.empty()) continue;

        std::sort(hits.begin(), hits.end(), [](const RayIntersection& a, const RayIntersection& b) {
            return a.dist < b.dist;
        });

        std::vector<RayIntersection> visible;
        visible.reserve(hits.size());
        for (const auto& hit : hits) {
            visible.push_back(hit);
            const Linedef& line = gLinedefs[hit.lineIndex];
            bool hasBack = (line.right >= 0 && line.left >= 0);
            if (!hasBack) break;

            const Sidedef& side = gSidedefs[hit.sideIndex];
            bool hasMiddle = !side.middle.empty() && side.middle != "-";
            bool middleMasked = hasMiddle && IsTextureMasked(side.middle);
            if (hasMiddle && !middleMasked) break;
        }

        float firstHitDist = visible.front().dist;
        float firstHitDistCorrected = firstHitDist * rayCorrection;
        if (gShowMap && (x % rayStep == 0)) {
            gRayHits.push_back({ gPlayer.x + rayDirX * firstHitDist, gPlayer.y + rayDirY * firstHitDist });
        }

        int topClip = 0;
        int bottomClip = height - 1;
        std::vector<FlatSpan> flatSpans;
        flatSpans.reserve(4);
        if (playerSector) {
            flatSpans.push_back({ playerSector, 0, height - 1, 0.0f, firstHitDistCorrected });
        }

        float centerY = centerYBase;
        auto drawSegment = [&](const Linedef& lineRef, const Sidedef& sideRef, const RayIntersection& hitRef, float correctedDistRef,
                               float topZ, float bottomZ, const std::string& texName, bool updateTop, bool updateBottom, bool solid) {
            if (topZ <= bottomZ) return;
            float topRel = topZ - gPlayer.z;
            float bottomRel = bottomZ - gPlayer.z;
            float screenTop = centerY - (topRel / correctedDistRef) * projPlane;
            float screenBottom = centerY - (bottomRel / correctedDistRef) * projPlane;
            if (screenBottom < screenTop) std::swap(screenBottom, screenTop);
            int top = static_cast<int>(screenTop);
            int bottom = static_cast<int>(screenBottom);
            if (bottom < topClip || top > bottomClip) return;
            int drawTop = std::max(top, topClip);
            int drawBottom = std::min(bottom, bottomClip);
            float screenWallHeight = std::max(1.0f, screenBottom - screenTop);

            const Texture* texture = FindTexture(texName);
            int texWidth = texture ? texture->width : 1;
            int texHeight = texture ? texture->height : 1;
            const Vertex& v1 = gVertices[lineRef.v1];
            const Vertex& v2 = gVertices[lineRef.v2];
            float lineLen = std::hypot(v2.x - v1.x, v2.y - v1.y);
            int texX = WrapCoord(static_cast<int>(std::floor(hitRef.u * lineLen + sideRef.xoff)), texWidth);

            for (int y = drawTop; y <= drawBottom; ++y) {
                if (y < 0 || y >= height) continue;
                float v = (screenWallHeight > 0.0f) ? (static_cast<float>(y - top) / screenWallHeight) : 0.0f;
                float worldZ = topZ - v * (topZ - bottomZ);
                int texY = WrapCoord(static_cast<int>(std::floor((topZ - worldZ) + sideRef.yoff)), texHeight);
                uint32_t color = DebugLineColor(hitRef.lineIndex);
                if (texture) {
                    color = texture->pixels[static_cast<size_t>(texY) * texWidth + texX];
                    if ((color & 0xFF000000u) == 0) continue;
                }
                for (int sx = 0; sx < rayStride && x + sx < width; ++sx) {
                    size_t idx = static_cast<size_t>(y) * width + (x + sx);
                    if (correctedDistRef < gWallDepth[idx]) {
                        gWallDepth[idx] = correctedDistRef;
                        gBackBuffer.pixels[idx] = color;
                    }
                }
            }

            if (solid) {
                topClip = bottomClip + 1;
                return;
            }
            if (updateTop) {
                topClip = std::max(topClip, drawBottom + 1);
            }
            if (updateBottom) {
                bottomClip = std::min(bottomClip, drawTop - 1);
            }
        };

        for (size_t hitIndex = 0; hitIndex < visible.size(); ++hitIndex) {
            const RayIntersection& hit = visible[hitIndex];
            const Linedef& line = gLinedefs[hit.lineIndex];
            int sideIndex = hit.sideIndex;
            if (sideIndex < 0 || sideIndex >= static_cast<int>(gSidedefs.size())) continue;
            const Sidedef& side = gSidedefs[sideIndex];
            int sectorIndex = side.sector;
            if (sectorIndex < 0 || sectorIndex >= static_cast<int>(gSectors.size())) continue;
            if (gDebugSingleSector && sectorIndex != playerSectorIndex) continue;
            const Sector& sector = gSectors[sectorIndex];
            const Sector* backSector = nullptr;
            if (line.right >= 0 && line.left >= 0) {
                int backIndex = (sideIndex == line.right) ? line.left : line.right;
                if (backIndex >= 0 && backIndex < static_cast<int>(gSidedefs.size())) {
                    int backSectorIndex = gSidedefs[backIndex].sector;
                    if (backSectorIndex >= 0 && backSectorIndex < static_cast<int>(gSectors.size())) {
                        backSector = &gSectors[backSectorIndex];
                    }
                }
            }

            float correctedDist = hit.dist * rayCorrection;
            if (correctedDist <= 0.001f) correctedDist = 0.001f;

            bool hasMiddle = !side.middle.empty() && side.middle != "-";
            bool middleMasked = backSector && hasMiddle && IsTextureMasked(side.middle);
            bool isPortal = backSector && (!hasMiddle || middleMasked);
            if (backSector) {
                if (sector.ceil > backSector->ceil) {
                    drawSegment(line, side, hit, correctedDist, static_cast<float>(sector.ceil), static_cast<float>(backSector->ceil), side.upper, true, false, false);
                }
                if (backSector->floor > sector.floor) {
                    drawSegment(line, side, hit, correctedDist, static_cast<float>(backSector->floor), static_cast<float>(sector.floor), side.lower, false, true, false);
                }
                if (hasMiddle) {
                    if (middleMasked) {
                        drawSegment(line, side, hit, correctedDist, static_cast<float>(sector.ceil), static_cast<float>(sector.floor), side.middle, false, false, false);
                    } else {
                        drawSegment(line, side, hit, correctedDist, static_cast<float>(sector.ceil), static_cast<float>(sector.floor), side.middle, false, false, true);
                        break;
                    }
                }
            } else {
                std::string texName = side.middle;
                if (texName.empty() || texName == "-") {
                    if (!side.upper.empty() && side.upper != "-") texName = side.upper;
                    else if (!side.lower.empty() && side.lower != "-") texName = side.lower;
                }
                drawSegment(line, side, hit, correctedDist, static_cast<float>(sector.ceil), static_cast<float>(sector.floor), texName, false, false, true);
                break;
            }

            if (!gDebugSingleSector && isPortal && backSector && topClip <= bottomClip) {
                float portalTopZ = std::min(static_cast<float>(sector.ceil), static_cast<float>(backSector->ceil));
                float portalBottomZ = std::max(static_cast<float>(sector.floor), static_cast<float>(backSector->floor));
                if (portalBottomZ >= portalTopZ) continue;

                float topRel = portalTopZ - gPlayer.z;
                float bottomRel = portalBottomZ - gPlayer.z;
                float screenTop = centerY - (topRel / correctedDist) * projPlane;
                float screenBottom = centerY - (bottomRel / correctedDist) * projPlane;
                if (screenBottom < screenTop) std::swap(screenBottom, screenTop);

                int winTop = std::clamp(static_cast<int>(screenTop), 0, height - 1);
                int winBottom = std::clamp(static_cast<int>(screenBottom), 0, height - 1);
                winTop = std::max(winTop, topClip);
                winBottom = std::min(winBottom, bottomClip);
                if (winTop > winBottom) continue;

                for (size_t i = 0; i < flatSpans.size(); ++i) {
                    FlatSpan span = flatSpans[i];
                    if (span.sector != &sector) continue;
                    if (winBottom < span.yStart || winTop > span.yEnd) continue;

                    flatSpans.erase(flatSpans.begin() + i);
                    --i;

                    float hitCorrectedDist = hit.dist * rayCorrection;
                    if (span.yStart < winTop) {
                        flatSpans.push_back({ span.sector, span.yStart, winTop - 1, span.minDist, hitCorrectedDist });
                    }
                    if (span.yEnd > winBottom) {
                        flatSpans.push_back({ span.sector, winBottom + 1, span.yEnd, span.minDist, hitCorrectedDist });
                    }
                }
                float hitCorrectedDist = hit.dist * rayCorrection;
                flatSpans.push_back({ backSector, winTop, winBottom, hitCorrectedDist, 1e9f });
            }

            if (topClip > bottomClip) break;
        }

        for (const auto& span : flatSpans) {
            if (!span.sector) continue;
            if (span.yStart > span.yEnd) continue;
            drawFlatsForSector(*span.sector, span.yStart, span.yEnd, span.minDist, span.maxDist);
        }

        if (x == width / 2) {
            std::ostringstream dbg;
            dbg << "Spans " << flatSpans.size() << " first " << static_cast<int>(firstHitDist);
            gPortalDebug = dbg.str();
        }
    }

    if (gGunLoaded && gGunPatch.width > 0) {
        float maxWidth = width * 0.15f;
        float scale = maxWidth / gGunPatch.width;
        int outW = static_cast<int>(std::round(gGunPatch.width * scale));
        int outH = static_cast<int>(std::round(gGunPatch.height * scale));
        int dstX = (width - outW) / 2;
        int dstY = height - outH;
        BlitPatchToBackBuffer(gGunPatch, dstX, dstY, scale);
    }

    int crossX = width / 2;
    int crossY = height / 2;
    uint32_t crossColor = 0xFFFFFFFFu;
    for (int dx = -4; dx <= 4; ++dx) {
        int x = crossX + dx;
        if (x < 0 || x >= width || crossY < 0 || crossY >= height) continue;
        gBackBuffer.pixels[static_cast<size_t>(crossY) * width + x] = crossColor;
    }
    for (int dy = -4; dy <= 4; ++dy) {
        int y = crossY + dy;
        if (y < 0 || y >= height || crossX < 0 || crossX >= width) continue;
        gBackBuffer.pixels[static_cast<size_t>(y) * width + crossX] = crossColor;
    }
}

static void DrawPixel(int x, int y, uint32_t color) {
    if (x < 0 || y < 0 || x >= gBackBuffer.width || y >= gBackBuffer.height) return;
    gBackBuffer.pixels[static_cast<size_t>(y) * gBackBuffer.width + x] = color;
}

static void DrawLine(int x0, int y0, int x1, int y1, uint32_t color) {
    int dx = std::abs(x1 - x0);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    while (true) {
        DrawPixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void RenderMapOverlay() {
    if (!gEnableOverlay || !gShowMap || gVertices.empty() || gLinedefs.empty()) return;

    float minX = gVertices[0].x;
    float maxX = gVertices[0].x;
    float minY = gVertices[0].y;
    float maxY = gVertices[0].y;
    for (const auto& v : gVertices) {
        minX = std::min(minX, v.x);
        maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y);
        maxY = std::max(maxY, v.y);
    }

    int pad = 10;
    int overlayW = gBackBuffer.width / 3;
    int overlayH = gBackBuffer.height / 3;
    int originX = gBackBuffer.width - overlayW - pad;
    int originY = pad;

    float spanX = std::max(1.0f, maxX - minX);
    float spanY = std::max(1.0f, maxY - minY);
    float scale = std::min((overlayW - pad * 2) / spanX, (overlayH - pad * 2) / spanY);

    uint32_t bg = 0xAA000000u;
    for (int y = 0; y < overlayH; ++y) {
        for (int x = 0; x < overlayW; ++x) {
            DrawPixel(originX + x, originY + y, bg);
        }
    }

    for (const auto& line : gLinedefs) {
        if (line.v1 < 0 || line.v2 < 0 || line.v1 >= static_cast<int>(gVertices.size()) || line.v2 >= static_cast<int>(gVertices.size())) continue;
        const Vertex& a = gVertices[line.v1];
        const Vertex& b = gVertices[line.v2];
        int x0 = originX + pad + static_cast<int>((a.x - minX) * scale);
        int y0 = originY + overlayH - pad - static_cast<int>((a.y - minY) * scale);
        int x1 = originX + pad + static_cast<int>((b.x - minX) * scale);
        int y1 = originY + overlayH - pad - static_cast<int>((b.y - minY) * scale);
        DrawLine(x0, y0, x1, y1, 0xFF00FF80u);
    }

    int px = originX + pad + static_cast<int>((gPlayer.x - minX) * scale);
    int py = originY + overlayH - pad - static_cast<int>((gPlayer.y - minY) * scale);
    for (const auto& hit : gRayHits) {
        int hx = originX + pad + static_cast<int>((hit.x - minX) * scale);
        int hy = originY + overlayH - pad - static_cast<int>((hit.y - minY) * scale);
        DrawLine(px, py, hx, hy, 0x80FFFF00u);
    }
    DrawLine(px - 5, py, px + 5, py, 0xFFFFFF00u);
    DrawLine(px, py - 5, px, py + 5, 0xFFFFFF00u);
    int dirX = px + static_cast<int>(std::cos(gPlayer.angle) * 12.0f);
    int dirY = py - static_cast<int>(std::sin(gPlayer.angle) * 12.0f);
    DrawLine(px, py, dirX, dirY, 0xFFFFFF00u);
}

static void UpdatePlayer(float dt) {
    float moveSpeed = 120.0f;
    float rotSpeed = 1.5f;
    float liftSpeed = 90.0f;
    float forwardMax = moveSpeed * 3.2f;
    float strafeMax = moveSpeed;
    float accelRate = 8.0f;
    float gravity = -600.0f;
    float eyeHeight = 41.0f;
    float jumpSpeed = 240.0f;
    float stepHeight = 24.0f;

    if (gKeys[VK_LEFT]) gPlayer.angle -= rotSpeed * dt;
    if (gKeys[VK_RIGHT]) gPlayer.angle += rotSpeed * dt;
    if (gMouseDeltaX != 0.0f) {
        gPlayer.angle += gMouseDeltaX * gMouseSensitivity;
        gMouseDeltaX = 0.0f;
    }
    if (gMouseDeltaY != 0.0f) {
        gPlayer.pitch -= gMouseDeltaY * gMousePitchSensitivity;
        gPlayer.pitch = std::clamp(gPlayer.pitch, -gMaxPitch, gMaxPitch);
        gMouseDeltaY = 0.0f;
    }

    float forward = 0.0f;
    float strafe = 0.0f;
    if (gKeys['W']) forward += 1.0f;
    if (gKeys['S']) forward -= 1.0f;
    if (gKeys['A']) strafe -= 1.0f;
    if (gKeys['D']) strafe += 1.0f;

    float inputLen = std::sqrt(forward * forward + strafe * strafe);
    if (inputLen > 1.0f) {
        forward /= inputLen;
        strafe /= inputLen;
    }


    float cosA = std::cos(gPlayer.angle);
    float sinA = std::sin(gPlayer.angle);
    float targetForward = forward * forwardMax;
    float targetStrafe = strafe * strafeMax;
    float targetVx = cosA * targetForward - sinA * targetStrafe;
    float targetVy = sinA * targetForward + cosA * targetStrafe;
    float blend = std::clamp(accelRate * dt, 0.0f, 1.0f);
    gPlayer.vx += (targetVx - gPlayer.vx) * blend;
    gPlayer.vy += (targetVy - gPlayer.vy) * blend;
    float nextX = gPlayer.x + gPlayer.vx * dt;
    float nextY = gPlayer.y + gPlayer.vy * dt;

    int currentSectorIndex = FindSectorByPoint(gPlayer.x, gPlayer.y);
    if (currentSectorIndex < 0 && gPlayerSector >= 0) {
        currentSectorIndex = gPlayerSector;
    }

    auto canMoveTo = [&](float x, float y, int baseSector) {
        int sectorIndex = FindSectorByPoint(x, y);
        if (sectorIndex < 0 || baseSector < 0) return -1;
        float nextFloor = static_cast<float>(gSectors[sectorIndex].floor) + eyeHeight;
        if (gPlayer.z + stepHeight < nextFloor) return -1;
        int heightSpan = gSectors[sectorIndex].ceil - gSectors[sectorIndex].floor;
        if (heightSpan <= gDoorHeightLimit) {
            const DoorState& door = gDoorStates[sectorIndex];
            float openCeil = door.active ? door.openCeil : static_cast<float>(gSectors[sectorIndex].ceil) + gDoorHeightLimit;
            float currentCeil = static_cast<float>(gSectors[sectorIndex].ceil);
            if (currentCeil < openCeil - 1.0f) return -1;
        }
        return sectorIndex;
    };

    int finalSector = currentSectorIndex;
    float finalX = gPlayer.x;
    float finalY = gPlayer.y;

    int steps = 4;
    float stepX = (nextX - gPlayer.x) / steps;
    float stepY = (nextY - gPlayer.y) / steps;
    for (int i = 0; i < steps; ++i) {
        float candidateX = finalX + stepX;
        float candidateY = finalY + stepY;

        int sectorX = canMoveTo(candidateX, finalY, finalSector);
        if (sectorX >= 0) {
            finalX = candidateX;
            finalSector = sectorX;
        } else {
            gPlayer.vx = 0.0f;
        }

        int sectorY = canMoveTo(finalX, candidateY, finalSector);
        if (sectorY >= 0) {
            finalY = candidateY;
            finalSector = sectorY;
        } else {
            gPlayer.vy = 0.0f;
        }
    }

    gPlayer.x = finalX;
    gPlayer.y = finalY;

    if (finalSector >= 0) {
        gPlayerSector = finalSector;
    } else if (gPlayerSector < 0) {
        gPlayerSector = FindNearestSector(gPlayer.x, gPlayer.y);
    }

    if (gPlayerSector >= 0 && gPlayerSector < static_cast<int>(gSectors.size())) {
        float floorZ = static_cast<float>(gSectors[gPlayerSector].floor) + eyeHeight;
        if (gKeys[VK_SPACE] && gPlayer.z <= floorZ + 0.1f && gPlayer.vz <= 0.0f) {
            gPlayer.vz = jumpSpeed;
        }
        gPlayer.vz += gravity * dt;
        gPlayer.z += gPlayer.vz * dt;
        if (gPlayer.z < floorZ) {
            gPlayer.z = floorZ;
            gPlayer.vz = 0.0f;
        }
    }

    UpdateOverlayHeights();
}

static void UpdateDoors(float dt) {
    if (gLinedefs.empty() || gVertices.empty() || gSectors.empty()) return;
    float triggerDist = 48.0f;
    float triggerDistSq = triggerDist * triggerDist;
    float openSpeed = 80.0f;
    float openDelta = 128.0f;

    for (const auto& line : gLinedefs) {
        if (line.v1 < 0 || line.v2 < 0 || line.v1 >= static_cast<int>(gVertices.size()) || line.v2 >= static_cast<int>(gVertices.size())) continue;
        if (line.right < 0 || line.left < 0) continue;
        if (line.right >= static_cast<int>(gSidedefs.size()) || line.left >= static_cast<int>(gSidedefs.size())) continue;

        int rightSector = gSidedefs[line.right].sector;
        int leftSector = gSidedefs[line.left].sector;
        if (rightSector < 0 || leftSector < 0) continue;
        if (rightSector >= static_cast<int>(gSectors.size()) || leftSector >= static_cast<int>(gSectors.size())) continue;

        const Sector& rs = gSectors[rightSector];
        const Sector& ls = gSectors[leftSector];
        int rHeight = rs.ceil - rs.floor;
        int lHeight = ls.ceil - ls.floor;
        bool heightDiff = rs.ceil != ls.ceil || rs.floor != ls.floor;
        if (!heightDiff) continue;
        int doorSector = -1;
        if (rHeight <= gDoorHeightLimit && rHeight < lHeight) doorSector = rightSector;
        else if (lHeight <= gDoorHeightLimit && lHeight < rHeight) doorSector = leftSector;
        else if (rHeight <= gDoorHeightLimit && rs.ceil < ls.ceil) doorSector = rightSector;
        else if (lHeight <= gDoorHeightLimit && ls.ceil < rs.ceil) doorSector = leftSector;
        if (doorSector < 0) continue;

        const Vertex& a = gVertices[line.v1];
        const Vertex& b = gVertices[line.v2];
        float distSq = DistPointToSegmentSq(gPlayer.x, gPlayer.y, a, b);
        if (distSq > triggerDistSq) continue;

        DoorState& door = gDoorStates[doorSector];
        if (!door.active) {
            door.active = true;
            door.closedCeil = static_cast<float>(gSectors[doorSector].ceil);
            door.openCeil = door.closedCeil + openDelta;
        }
        door.opening = true;
    }

    for (size_t s = 0; s < gSectors.size(); ++s) {
        DoorState& door = gDoorStates[s];
        if (!door.active || !door.opening) continue;
        float current = static_cast<float>(gSectors[s].ceil);
        float target = door.openCeil;
        if (current < target) {
            current = std::min(target, current + openSpeed * dt);
            gSectors[s].ceil = static_cast<int16_t>(std::round(current));
        }
    }
}

static std::string GetExeDir() {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(NULL, path, MAX_PATH);
    std::string full(path);
    size_t pos = full.find_last_of("\\/");
    if (pos == std::string::npos) return ".";
    return full.substr(0, pos);
}

static bool FileExists(const std::string& path) {
    DWORD attrs = GetFileAttributesA(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string FindAnyWadInDir(const std::string& dir) {
    std::string pattern = dir + "\\*.wad";
    WIN32_FIND_DATAA data = {};
    HANDLE handle = FindFirstFileA(pattern.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) return "";
    std::string found = dir + "\\" + data.cFileName;
    FindClose(handle);
    return found;
}

static std::string ParseFirstArg(const char* cmdLine) {
    if (!cmdLine) return "";
    while (*cmdLine == ' ') ++cmdLine;
    if (*cmdLine == '\0') return "";

    std::string out;
    if (*cmdLine == '"') {
        ++cmdLine;
        while (*cmdLine && *cmdLine != '"') {
            out.push_back(*cmdLine++);
        }
    } else {
        while (*cmdLine && *cmdLine != ' ') {
            out.push_back(*cmdLine++);
        }
    }
    return out;
}

static void UpdateMouseCenter() {
    if (!gHwnd) return;
    RECT rect = {};
    if (!GetClientRect(gHwnd, &rect)) return;
    POINT center{ (rect.right - rect.left) / 2, (rect.bottom - rect.top) / 2 };
    POINT screen = center;
    ClientToScreen(gHwnd, &screen);
    gMouseCenter = screen;
}

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_DESTROY:
        gRunning = false;
        PostQuitMessage(0);
        return 0;
    case WM_SIZE: {
        int width = LOWORD(lParam);
        int height = HIWORD(lParam);
        ResizeBackBuffer(width, height);
        UpdateMouseCenter();
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam < 256) gKeys[wParam] = true;
        if (wParam == 'M' && gEnableOverlay) gShowMap = !gShowMap;
        if (wParam == VK_ESCAPE) {
            gRunning = false;
            PostQuitMessage(0);
        }
        return 0;
    case WM_KEYUP:
        if (wParam < 256) gKeys[wParam] = false;
        return 0;
    case WM_INPUT: {
        UINT size = 0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
        if (size == 0) return 0;
        std::vector<uint8_t> buffer(size);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buffer.data(), &size, sizeof(RAWINPUTHEADER)) != size) return 0;
        const RAWINPUT* raw = reinterpret_cast<const RAWINPUT*>(buffer.data());
        if (raw->header.dwType == RIM_TYPEMOUSE) {
            if ((raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0) {
                gMouseDeltaX += static_cast<float>(raw->data.mouse.lLastX);
                gMouseDeltaY += static_cast<float>(raw->data.mouse.lLastY);
            }
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        PresentBackBuffer();
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR lpCmdLine, int nCmdShow) {
    const wchar_t CLASS_NAME[] = L"DoomCloneWindow";

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    if (!RegisterClassW(&wc)) return 0;

    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);

    gHwnd = CreateWindowExW(
        0,
        CLASS_NAME,
        L"WAD Doom Clone (Minimal)",
        WS_POPUP,
        0,
        0,
        screenW,
        screenH,
        NULL,
        NULL,
        hInstance,
        NULL
    );

    if (gHwnd == NULL) return 0;

    ShowWindow(gHwnd, nCmdShow);
    ResizeBackBuffer(screenW, screenH);
    UpdateMouseCenter();
    ShowCursor(FALSE);

    RAWINPUTDEVICE rid = {};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02;
    rid.dwFlags = RIDEV_INPUTSINK;
    rid.hwndTarget = gHwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    std::string argPath = ParseFirstArg(lpCmdLine);
    std::string wadPath;
    if (!argPath.empty()) {
        wadPath = argPath;
        if (!FileExists(wadPath)) {
            std::string local = GetExeDir() + "\\" + argPath;
            if (FileExists(local)) wadPath = local;
        }
    }
    if (wadPath.empty() || !FileExists(wadPath)) {
        std::string exeDir = GetExeDir();
        std::string freedoom = exeDir + "\\freedoom.wad";
        std::string freedoom1 = exeDir + "\\freedoom1.wad";
        if (FileExists(freedoom)) wadPath = freedoom;
        else if (FileExists(freedoom1)) wadPath = freedoom1;
        else wadPath = FindAnyWadInDir(exeDir);
    }
    if (!LoadWad(wadPath)) {
        MessageBoxA(gHwnd, "Failed to load WAD. Pass a .wad path on the command line or place freedoom.wad next to the exe.", "WAD Load Error", MB_ICONERROR);
        return 0;
    }

    LoadTextures();
    LoadFlats();
    gGunLoaded = LoadGunPatch();
    std::string mapName = FindFirstMapName();
    if (mapName.empty()) {
        MessageBoxA(gHwnd, "No map lumps found in this WAD.", "WAD Map Error", MB_ICONERROR);
        return 0;
    }
    LoadMapLumps(mapName);
    BuildOverlay(wadPath, mapName);

    std::string title = "WAD Doom Clone - " + wadPath + " - " + mapName;
    SetWindowTextA(gHwnd, title.c_str());

    LARGE_INTEGER freq = {};
    LARGE_INTEGER last = {};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);

    MSG msg = {};
    while (gRunning) {
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) gRunning = false;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        LARGE_INTEGER now = {};
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
        if (dt < gTargetFrame) {
            DWORD sleepMs = static_cast<DWORD>((gTargetFrame - dt) * 1000.0f);
            if (sleepMs > 0) Sleep(sleepMs);
            QueryPerformanceCounter(&now);
            dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
        }
        if (dt > 0.1f) dt = 0.1f;
        last = now;

        UpdatePlayer(dt);
        UpdateDoors(dt);
        RenderScene();
        RenderMapOverlay();
        PresentBackBuffer();
    }

    return 0;
}
