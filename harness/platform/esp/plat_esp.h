// What a device tells the ESP-IDF platform layer about her storage, beyond plat.h
#pragma once
#include <stddef.h>

// A file is written whole beside the one it replaces, named with this, then put in its place (plat_rename). Neither
// name can be one of her own files: she cannot use '~'
#define PLAT_NEW ".new~"

// The bytes her storage can hold; NULL: more than she is allowed anyway
void plat_volume_is(size_t (*bytes)(void));

// Finishes or undoes each change that a power cut left half done, in this folder and those in it. Once, before anything
// reads her storage
void plat_finish_changes(const char *root);
