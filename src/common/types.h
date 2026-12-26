#ifndef TYPES_H
#define TYPES_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* İş parçacığı ve tampon isimlerinin maksimum uzunluğu */
#define MAX_NAME_LENGTH 32

/* Logdaki "R<numara>(<tampon adı>)" metni için yeterli uzunluk */
#define LOG_RESOURCE_LENGTH (MAX_NAME_LENGTH + 24)

/* Geçerli bir tampon bağlantısı olmadığını belirtir */
#define NO_BUFFER SIZE_MAX

/* İş parçacığı türleri */
typedef enum {
    THREAD_PRODUCER,
    THREAD_CONSUMER,
    THREAD_TRANSFORMER
} ThreadType;

/* İş parçacığının çalışma durumları */
typedef enum {
    THREAD_CREATED,
    THREAD_RUNNING,
    THREAD_WAITING,
    THREAD_BLOCKED,
    THREAD_TERMINATED
} ThreadState;

/* Tampon yapılandırma bilgileri */
typedef struct {
    char name[MAX_NAME_LENGTH];
    size_t capacity;
} BufferConfig;

/* İş parçacığı yapılandırma bilgileri */
typedef struct {
    char name[MAX_NAME_LENGTH];

    ThreadType type;

    size_t input_buffer;
    size_t output_buffer;

    unsigned int interval_ms;
} ThreadConfig;

/* Simülasyonun genel yapılandırması */
typedef struct {
    unsigned int duration_seconds;

    size_t buffer_count;
    size_t thread_count;

    BufferConfig *buffers;
    ThreadConfig *threads;
} SimulationConfig;

#endif
