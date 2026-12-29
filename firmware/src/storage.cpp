#include "storage.h"
#include "pins.h"
#include <SD.h>
#include <SPI.h>
#include <string.h>

constexpr int MAX_BOOKS = 50;
constexpr int MAX_NAME_LEN = 128;

static char bookNames[MAX_BOOKS][MAX_NAME_LEN];
static int bookCount = 0;
static uint32_t bookOpens[MAX_BOOKS];
static File bookFile;
static File cacheFile;

bool storageInit(){
    if (!SD.begin(SD_CS, SPI, 1000000)){
        return false;
    }
    SD.mkdir("/state");
    return true;
}

static bool isBook(File& f){
    const char* ext = strrchr(f.name(), '.');
    if (f.isDirectory()){ return false;}
    if (f.name()[0] == '.'){ return false;}
    if (strlen(f.name()) >= MAX_NAME_LEN) { return false; }

    if (ext == nullptr){ return false;}
    else if (strcasecmp(ext, ".txt") == 0 || strcasecmp(ext, ".epub") == 0){
        return true;
    }
    return false;

}

static bool isImage(File& f){
    const char* ext = strrchr(f.name(), '.');
    if (f.isDirectory()){ return false;}
    if (f.name()[0] == '.'){ return false;}
    if (f.size() != IMAGE_BYTES){ return false;}

    if (ext == nullptr){ return false;}
    else if (strcasecmp(ext, ".bin") == 0){
        return true;
    }
    return false;
}

static int countImages(){
    int count = 0;
    File dir = SD.open("/screensavers");
    if (!dir || !dir.isDirectory()){
        dir.close();
        return 0;
    }
    File f = dir.openNextFile();
    while (f){
        if (isImage(f)){
            count += 1;
        }
        f.close();
        f = dir.openNextFile();
    }
    f.close();
    dir.close();
    return count;
}

static uint32_t loadOpens(const char* name){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.cnt", name);
    File cntFile = SD.open(path);
    if (!cntFile){ return 0;}
    uint32_t opens = 0;
    size_t written = cntFile.read((uint8_t*)&opens, sizeof(opens));
    cntFile.close();
    if (written != sizeof(opens)){
        return 0;
    }
    return opens;
}

static bool saveOpens(const char* name, uint32_t opens){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.cnt", name);
    File cntFile = SD.open(path, FILE_WRITE);
    if (!cntFile){ return false;}
    size_t written  = cntFile.write((uint8_t*)&opens, sizeof(opens));
    cntFile.close();
    return (written == sizeof(opens));
}

static void swapBooks(int a, int b){
    char tmpName[MAX_NAME_LEN];
    strlcpy(tmpName, bookNames[a], MAX_NAME_LEN);
    strlcpy(bookNames[a], bookNames[b], MAX_NAME_LEN);
    strlcpy(bookNames[b], tmpName, MAX_NAME_LEN);
    uint32_t tmpOpens = bookOpens[a];
    bookOpens[a] = bookOpens[b];
    bookOpens[b] = tmpOpens;
}

static void sortBooks(){
    for (int i = 0; i < bookCount; i++){
        for (int j = i +1; j < bookCount; j++){
            if (bookOpens[j] > bookOpens[i]){
                swapBooks(i, j);
            }
        }
    }
}

int storageListBooks(){
    bookCount = 0;
    File dir = SD.open("/books");
    if (!dir || !dir.isDirectory()){
        dir.close();
        return 0;
    } 
    File f = dir.openNextFile();
    while (f && bookCount < MAX_BOOKS){
        
        if (isBook(f)){
            strlcpy(bookNames[bookCount], f.name(), MAX_NAME_LEN);
            bookOpens[bookCount] = loadOpens(bookNames[bookCount]);
            bookCount += 1;
        }
        f.close();
        f = dir.openNextFile();
    }
    f.close();
    dir.close();
    sortBooks();
    return bookCount;
}

const char* storageBookName(int index){
    if (index < 0 || index >= bookCount){
        return nullptr;
    }
    else{
        return bookNames[index];
    }
}

bool storageMarkOpened(int index){
    bookOpens[index] = bookOpens[0] + 1;
    return saveOpens(bookNames[index], bookOpens[index]);
}

bool storageOpenBook(const char* name){
    bookFile.close();

    char path[140];
    snprintf(path, sizeof(path), "/books/%s", name);

    bookFile = SD.open(path);
    return bookFile;
}

int storageReadBook(char* buf, int maxLen){
    if (!bookFile) {
        buf[0] = '\0';
        return 0;
    }
    int num = bookFile.read((uint8_t*)buf, maxLen-1);
    buf[num] = '\0';
    return num;
}

void storageCloseBook(){
    bookFile.close();
}

bool storageSeek(uint32_t pos){
    if (!bookFile){
        return false;
    }
    bool x = bookFile.seek(pos);
    return x;
}

bool storageSavePos(const char* name, uint32_t pos, uint8_t style){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.pos", name);
    File posFile = SD.open(path, FILE_WRITE);
    if (!posFile){ return false;}
    size_t written = posFile.write((uint8_t*)&pos, sizeof(pos));
    written += posFile.write(style);
    posFile.close();
    return (written == sizeof(pos) + 1);
}

uint32_t storageLoadPos(const char* name, uint8_t* style){
    *style = 0;
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.pos", name);
    File posFile = SD.open(path);
    if (!posFile){ return 0;}
    uint32_t pos = 0;
    size_t got = posFile.read((uint8_t*)&pos, sizeof(pos));
    int s = posFile.read();
    posFile.close();
    if (got != sizeof(pos)){ return 0;}
    if (s > 0){ *style = s;}
    return pos;
}

bool storageOpenCache(const char* name){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.txt", name);
    cacheFile = SD.open(path, FILE_WRITE);
    return cacheFile;
}

bool storageWriteCache(const uint8_t* buf, int len){
    if (!cacheFile){ return false;}
    size_t written = cacheFile.write(buf, len);
    return written == (size_t)len;
}

void storageCloseCache(){
    cacheFile.close();
}

uint32_t storageCachePos(){
    if (!cacheFile){ return 0;}
    return cacheFile.position();
}

bool storageSaveChapters(const char* name, const uint32_t* starts, int count){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.chp", name);
    File chpFile = SD.open(path, FILE_WRITE);
    if (!chpFile){ return false;}
    size_t want = count * sizeof(uint32_t);
    size_t written = chpFile.write((const uint8_t*)starts, want);
    chpFile.close();
    return written == want;
}

bool storageOpenCacheRead(const char* name){
    bookFile.close();

    char path[140];
    snprintf(path, sizeof(path), "/state/%s.txt", name);

    bookFile = SD.open(path);
    return bookFile;
}

uint32_t storageBookSize(){
    if (!bookFile){ return 0;}
    return bookFile.size();
}

int storageReadBytes(uint8_t* buf, int len){
    if (!bookFile){ return 0;}
    return bookFile.read(buf, len);
}

bool storageSaveSize(const char* name, uint32_t size){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.siz", name);
    File sizFile = SD.open(path, FILE_WRITE);
    if (!sizFile){ return false;}
    size_t written  = sizFile.write((uint8_t*)&size, sizeof(size));
    sizFile.close();
    return (written == sizeof(size));
}

uint32_t storageLoadSize(const char* name){
    char path[140];
    snprintf(path, sizeof(path), "/state/%s.siz", name);
    File sizFile = SD.open(path);
    if (!sizFile){ return 0;}
    uint32_t size = 0;
    size_t written = sizFile.read((uint8_t*)&size, sizeof(size));
    sizFile.close();
    if (written != sizeof(size)){
        return 0;
    }
    return size;
}

bool storageNextImage(uint8_t* buf){
    int count = countImages();
    if (count == 0){ return false;}
    uint32_t turn = loadOpens("screensaver");
    int want = turn % count;

    int n = 0;
    int got = 0;
    File dir = SD.open("/screensavers");
    File f = dir.openNextFile();
    while (f){
        if (isImage(f)){
            if (n == want){
                got = f.read(buf, IMAGE_BYTES);
            }
            n++;
        }
        f.close();
        f = dir.openNextFile();
    }
    f.close();
    dir.close();
    saveOpens("screensaver", turn +1);
    return got == IMAGE_BYTES;
}

void storageEnd(){
    storageCloseBook();
    storageCloseCache();
    SD.end();
}