#pragma once
#include <stdint.h>

constexpr int IMAGE_BYTES = 5000;

bool storageInit();

int storageListBooks();

const char* storageBookName(int index);

bool storageMarkOpened(int index);

bool storageOpenBook(const char* name);

int storageReadBook(char* buf, int maxLen);

void storageCloseBook();

bool storageSeek(uint32_t pos);

bool storageSavePos(const char* name, uint32_t pos, uint8_t style);

uint32_t storageLoadPos(const char* name, uint8_t* style);

uint32_t storageBookSize();

int storageReadBytes(uint8_t* buf, int len);

bool storageOpenCache(const char* name);

bool storageWriteCache(const uint8_t* buf, int len);

void storageCloseCache();

uint32_t storageCachePos(); // bytes written to the open cache so far; 0 if none open

bool storageSaveChapters(const char* name, const uint32_t* starts, int count); // write count positions to /state/<name>.chp, 4 bytes each

bool storageOpenCacheRead(const char* name);

bool storageSaveSize(const char* name, uint32_t size);

uint32_t storageLoadSize(const char* name);

bool storageNextImage(uint8_t* buf);

void storageEnd();