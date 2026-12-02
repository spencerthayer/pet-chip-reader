#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct FuriMutex FuriMutex;
typedef struct FuriThread FuriThread;
typedef struct FuriString FuriString;
typedef int FuriStatus;
typedef enum {FuriMutexTypeNormal} FuriMutexType;
typedef int32_t (*FuriThreadCallback)(void*);
#define FuriWaitForever UINT32_MAX
#define UNUSED(x) ((void)(x))
#define furi_assert(x) assert(x)
#define furi_check(x) assert(x)
#define furi_crash(message) do { (void)(message); abort(); } while(0)
#define COUNT_OF(x) (sizeof(x) / sizeof((x)[0]))
#define FURI_CRITICAL_ENTER() int __furi_critical_info = (mock_critical_enter(), 0)
#define FURI_CRITICAL_EXIT() ((void)__furi_critical_info, mock_critical_exit())
void mock_critical_enter(void);
void mock_critical_exit(void);
uint32_t furi_get_tick(void);
uint32_t furi_kernel_get_tick_frequency(void);
void furi_delay_ms(uint32_t milliseconds);
FuriMutex* furi_mutex_alloc(FuriMutexType type);
FuriStatus furi_mutex_acquire(FuriMutex* mutex, uint32_t timeout);
FuriStatus furi_mutex_release(FuriMutex* mutex);
void furi_mutex_free(FuriMutex* mutex);
FuriThread* furi_thread_alloc_ex(const char*, uint32_t, FuriThreadCallback, void*);
void furi_thread_start(FuriThread* thread);
bool furi_thread_join(FuriThread* thread);
void furi_thread_free(FuriThread* thread);
void* furi_record_open(const char* name);
void furi_record_close(const char* name);
FuriString* furi_string_alloc(void);
void furi_string_free(FuriString* string);
const char* furi_string_get_cstr(FuriString* string);
void furi_string_printf(FuriString* string, const char* format, ...);
void furi_string_cat_printf(FuriString* string, const char* format, ...);
void furi_string_cat(FuriString* string, const char* value);
