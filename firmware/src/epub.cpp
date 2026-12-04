#include "epub.h"
#include <rom/miniz.h>
#include <stdint.h>
#include "storage.h"
#include <string.h>
#include <Arduino.h>



static uint16_t cdCount = 0;
static uint32_t cdOffset = 0;

struct ZipEntry {
    uint16_t method;
    uint32_t compSize;
    uint32_t uncompSize;
    uint32_t localOffset;
};

static uint8_t inBuf[1024];

static uint8_t dict[TINFL_LZ_DICT_SIZE];

static tinfl_decompressor inflator;

static uint8_t outBuf[512];

static int outLen = 0;

static bool inTag = false;

static bool lastSpace = true;

static char tagName[8];

static int tagLen = 0;

static bool nameDone = false;

static bool inBody= false;

static bool inEntity = false;

static char entName[8];

static int entLen = 0;

static uint8_t prev1 = 0;

static uint8_t prev2 = 0;

static char opfPath[128];

static int opfLen = 0;

static int matchPos = 0;

static bool copying = false;

static uint16_t rd16(const uint8_t* p){
    return p[0] | (p[1] << 8);
}

static uint32_t rd32(const uint8_t* p){
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool endsWith(const char* s, const char* end){
    int lenS = strlen(s);
    int lenE = strlen(end);
    if (lenE>lenS){
        return false;
    }
    return strcmp(end, s + (lenS-lenE)) == 0;
}

static bool readEOCD(){
    uint32_t size = storageBookSize();
    if (size < 22){ return false;}
    if (!storageSeek(size - 22)){ return false;}
    uint8_t eocd[22];
    if (storageReadBytes(eocd, 22) != 22){ return false;}
    if (rd32(eocd) != 0x06054b50){ return false;}
    cdCount = rd16(eocd + 10);
    cdOffset = rd32(eocd + 16);
    return true;
}

// TEST (stage 1): prints every file name in the zip
/*
static void listFiles(){
    uint32_t pos = cdOffset;
    for (int i=0; i < cdCount; i++){
        if (!storageSeek(pos)){ return; }
        uint8_t h[46];
        if (storageReadBytes(h, 46) != 46){ return;}
        if (rd32(h) != 0x02014b50){ return;}
        uint16_t nameLen = rd16(h + 28);
        uint16_t extraLen = rd16(h + 30);
        uint16_t commentLen = rd16(h + 32);
        char name[128];
        int n = nameLen;
        if (n > (int)sizeof(name) - 1){
            n = sizeof(name) - 1;
        }
        storageReadBytes((uint8_t*)name, n);
        name[n] = '\0';
        Serial.println(name);
        pos += 46 + nameLen + extraLen + commentLen;
    }
}
*/

static bool findFile(const char* want, ZipEntry* out){
    uint32_t pos = cdOffset;
    for (int i=0; i < cdCount; i++){
    if (!storageSeek(pos)){ return false; }
    uint8_t h[46];
    if (storageReadBytes(h, 46) != 46){ return false;}
    if (rd32(h) != 0x02014b50){ return false;}
    uint16_t nameLen = rd16(h + 28);
    uint16_t extraLen = rd16(h + 30);
    uint16_t commentLen = rd16(h + 32);
    char name[128];
        int n = nameLen;
        if (n > (int)sizeof(name) - 1){
            n = sizeof(name) - 1;
        }
        storageReadBytes((uint8_t*)name, n);
        name[n] = '\0';
        if (strcmp(name, want) == 0){
            out->method = rd16(h + 10);
            out->compSize = rd32(h + 20);
            out->uncompSize = rd32(h + 24);
            out->localOffset = rd32(h + 42);
            return true;
        }
        pos += 46 + nameLen + extraLen + commentLen;
    }
    return false;
}

static uint32_t dataStart(const ZipEntry* e){
    if (!storageSeek(e->localOffset)){ return 0;}
    uint8_t lh[30];
    if (storageReadBytes(lh, 30) != 30){ return 0;}
    if (rd32(lh) != 0x04034b50){ return 0;}
    uint16_t nameLen = rd16(lh+26);
    uint16_t extraLen = rd16(lh+28);
    return e->localOffset + 30 + nameLen + extraLen;
}

static bool findChapter(ZipEntry* out){
    uint32_t pos = cdOffset;
    for (int i=0; i < cdCount; i++){
    if (!storageSeek(pos)){ return false; }
    uint8_t h[46];
    if (storageReadBytes(h, 46) != 46){ return false;}
    if (rd32(h) != 0x02014b50){ return false;}
    uint16_t nameLen = rd16(h + 28);
    uint16_t extraLen = rd16(h + 30);
    uint16_t commentLen = rd16(h + 32);
    char name[128];
        int n = nameLen;
        if (n > (int)sizeof(name) - 1){
            n = sizeof(name) - 1;
        }
        storageReadBytes((uint8_t*)name, n);
        name[n] = '\0';
        if (endsWith(name, ".xhtml") || endsWith(name, ".html") || endsWith(name, ".htm")){
            out->method = rd16(h + 10);
            out->compSize = rd32(h + 20);
            out->uncompSize = rd32(h + 24);
            out->localOffset = rd32(h + 42);
            Serial.println(name);
            return true;
        }
        pos += 46 + nameLen + extraLen + commentLen;
    }
    return false;
}

static bool flushOut(){
    if (outLen == 0){
        return true;
    }
    bool ok = storageWriteCache(outBuf, outLen);
    outLen = 0;
    return ok;
}

static bool outByte(uint8_t c){
    if (outLen == (int)sizeof(outBuf) && !flushOut()){ return false;}
    outBuf[outLen] = c;
    outLen += 1;
    return true;
}

static bool isBreak(const char* t){
    if (strcmp(t, "/p") == 0){
        return true;
    }
    if (strcmp(t, "br") == 0){
        return true;
    }
    if (strcmp(t, "/h1") == 0){
        return true;
    }
    if (strcmp(t, "/h2") == 0){
        return true;
    }
    if (strcmp(t, "/h3") == 0){
        return true;
    }
    if (strcmp(t, "/h4") == 0){
        return true;
    }
    if (strcmp(t, "/h5") == 0){
        return true;
    }
    if (strcmp(t, "/h6") == 0){
        return true;
    }
    return false;
}

static char styleMarker(const char* n){
    if (strcmp(n, "b") == 0 || strcmp(n, "strong") == 0){
        return MARK_BOLD;
    }
    if (strcmp(n, "i") == 0 || strcmp(n, "em") == 0){
        return MARK_ITALIC;
    }
    if (strcmp(n, "/b") == 0 || strcmp(n, "/strong") == 0 || strcmp(n, "/i") == 0 || strcmp(n, "/em") == 0){
        return MARK_NORMAL;
    }
    return 0;
}

static char entityChar(const char* n){
    if (strcmp(n, "amp") == 0){
        return '&';
    }
    if (strcmp(n, "lt") == 0){
        return '<';
    }
    if (strcmp(n, "gt") == 0){
        return '>';
    }
    if (strcmp(n, "quot") == 0){
        return '"';
    }
    if (strcmp(n, "apos") == 0){
        return '\'';
    }
    if (strcmp(n, "nbsp") == 0){
        return ' ';
    }
    if (strcmp(n, "#8216") == 0 || strcmp(n, "#8217") == 0){
        return '\'';
    }
    if (strcmp(n, "#8220") == 0 || strcmp(n, "#8221") == 0){
        return '"';
    }
    if (strcmp(n, "#8211") == 0 || strcmp(n, "#8212") == 0){
        return '-';
    }
    return 0;
}

static char utf8Char(uint8_t p2, uint8_t p1, uint8_t c){
    if (p2 == 0xE2 && p1 == 0x80 && (c == 0x98 || c == 0x99)){
        return '\'';
    }
    if (p2 == 0xE2 && p1 == 0x80 && (c == 0x9C || c == 0x9D)){
        return '"';
    }
    if (p2 == 0xE2 && p1 == 0x80 && (c == 0x93 || c == 0x94)){
        return '-';
    }
    if (p1 == 0xC2 && c == 0xA0){
        return ' ';
    }
    return 0;
}

static bool parseChunk(const uint8_t* data, size_t len){
    for (size_t i=0; i<len; i++){
        uint8_t c = data[i];
        if (inTag){
            if (c == '>'){
                inTag = false;
                tagName[tagLen] = '\0';
                if (strcmp("body",tagName) == 0){
                    inBody = true;
                }
                if (isBreak(tagName) && inBody){
                    if (!outByte('\n')){ return false;}
                    lastSpace = true;
                }
                char m = styleMarker(tagName);
                if (m != 0 && inBody){
                    if (!outByte(m)){ return false;}
                }
            }
            else if (c == ' ' || c == '\n' || c == '\r'|| c == '\t' || (c == '/' && tagLen > 0)){
                nameDone = true;
            }
            else if (!nameDone && tagLen <7){
                tagName[tagLen] = c;
                tagLen++;
            }
            continue;
        }
        if (c == '<'){
            inTag = true;
            tagLen = 0;
            nameDone = false;
            continue;
        }
        if (!inBody){ continue;}
        if (inEntity){
            if (c == ';'){
                inEntity = false;
                entName[entLen] = '\0';
                char r = entityChar(entName);
                if (r != 0){
                    if (!outByte(r)){ return false;}
                    lastSpace = (r == ' ');
                }
            }
            else if (entLen<7){
                entName[entLen] = c;
                entLen++;
            }
            continue;
        }
        if (c == '&'){
            inEntity = true;
            entLen = 0;
            continue;
        }
        if (c >= 0x80){
            char r = utf8Char(prev2, prev1, c);
            prev2 = prev1;
            prev1 = c;
            if (r != 0){
                    if (!outByte(r)){ return false;}
                    lastSpace = (r == ' ');
                }
            continue;
        }
        if (c == ' ' || c == '\n' || c == '\r'|| c == '\t'){
            if (lastSpace){ continue;}
            lastSpace = true;
            c = ' ';
        }
        else{
            lastSpace = false;
        }
        if (!outByte(c)){ return false;}
    }
    return true;
}

using Sink = bool (*)(const uint8_t* data, size_t len); 

static bool inflateFile(const ZipEntry* e, Sink sink){
    uint32_t start = dataStart(e);
    if (start == 0 || !storageSeek(start)){ return false;}
    tinfl_init(&inflator);
    uint32_t left = e->compSize;
    size_t inPos = 0;
    size_t inAvail = 0;
    size_t dictPos = 0;
    while (true) {
        if (inAvail == 0 && left >0){
            int n = left;
            if (n > (int)sizeof(inBuf)){
                n = sizeof(inBuf);
            }
            int got = storageReadBytes(inBuf, n);
            if (got<= 0){
                Serial.println("read failed");
                return false;
            }
            left -= got;
            inAvail = got;
            inPos = 0;
        }
        size_t inSize = inAvail;
        size_t outSize = TINFL_LZ_DICT_SIZE - dictPos;
        int flags = 0;
        if (left>0){
            flags |= TINFL_FLAG_HAS_MORE_INPUT;
        }
        tinfl_status status = tinfl_decompress(&inflator, inBuf+inPos, &inSize, dict, dict+dictPos, &outSize, flags);
        inPos += inSize;
        inAvail -= inSize;
        if (!sink(dict + dictPos, outSize)) { return false;}
        dictPos += outSize;
        if (dictPos == TINFL_LZ_DICT_SIZE){
            dictPos = 0;
        }
        if (status == TINFL_STATUS_DONE){
            break;
        }
        if (status < 0){
            Serial.println("inflate failed");
            return false;
        }
    }
    return true;
}

static bool inflateToCache(const ZipEntry* e){
    inTag = false;
    outLen = 0;
    lastSpace = true;
    inBody = false;
    inEntity = false;
    prev1 = 0;
    prev2 = 0;
    if(!inflateFile(e, parseChunk)){ return false;}
    return flushOut();
}

static bool pathScan(const uint8_t* data, size_t len){
    const char* key = "full-path=\"";
    int keyLen = strlen(key);
    for (size_t i = 0; i < len; i++){
        char c = data[i];
        if (copying){
            if (c == '"'){
                copying = false;
                opfPath[opfLen] = '\0';
            }
            else if (opfLen < (int)sizeof(opfPath) - 1){
                opfPath[opfLen] = c;
                opfLen++;
            }
            continue;
        }
        if (c == key[matchPos]){
            matchPos++;
            if (matchPos == keyLen){
                copying = true;
                opfLen = 0;
                matchPos = 0;
            }
        }
        else{
            matchPos = 0;
            if (c == key[0]){
                matchPos = 1;
            }
        }
    }
    return true;
}

static bool readOpfPath(){
    opfPath[0] = '\0';
    opfLen = 0;
    matchPos = 0;
    copying = false;
    ZipEntry e;
    if (!findFile("META-INF/container.xml", &e)){ return false;}
    if (!inflateFile(&e, pathScan)){ return false;}
    return opfPath[0] != '\0';
}

// TEST (stage 2): checks mimetype, inflates first chapter to cache
/*
bool epubTest(const char* name){
    if (!storageOpenBook(name)){ return false;}
    if (!readEOCD()){ 
        Serial.println("not a zip");
        return false;
    }
    Serial.println(cdCount);
    ZipEntry e;
    if (!findFile("mimetype", &e)){
        Serial.println("no mimetype");
        return false;
    }
    uint32_t start = dataStart(&e);
    if (start == 0 || !storageSeek(start)){
        Serial.println("bad local header");
        return false;
    }
    char buf[64];
    int n = e.compSize;
    if (n > 63){n=63;}
    int got = storageReadBytes((uint8_t*)buf, n);
    buf[got] = '\0';
    Serial.println(buf);
    if (!findChapter(&e)){
        Serial.println("no chapter");
        return false;
    }
    Serial.println(e.method);
    Serial.println(e.uncompSize);
    if (!storageOpenCache(name)){
        Serial.println("cache open failed");
        return false;
    }
    bool ok = inflateToCache(&e);
    storageCloseCache();
    if (!ok){
        Serial.println("inflate to cache failed");
        return false;
    }
    Serial.println("cache written");
    return true;
}
*/

bool epubBuildCache(const char* name){
    if(!storageOpenBook(name)){ return false;}
    if(!readEOCD()){ return false;}
    ZipEntry e;
    if (!findChapter(&e)){ return false;}
    if (!storageOpenCache(name)){ return false;}
    bool ok = inflateToCache(&e);
    storageCloseCache();
    return ok;
}

bool epubIsEpub(const char* name){
    return endsWith(name, ".epub");
}