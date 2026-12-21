#ifndef BUFFER_H
#define BUFFER_H

#include "common/types.h"
#include <stdatomic.h>

/* Tamponun iç yapısı buffer.c içerisinde tanımlanacaktır. */
typedef struct Buffer Buffer;

Buffer *buffer_create(const BufferConfig *config, size_t id);

void buffer_destroy(Buffer *buffer);

int buffer_push(Buffer *buffer, int value,
                size_t thread_id, const atomic_bool *stop);

int buffer_pop(Buffer *buffer, int *value,
               size_t thread_id, const atomic_bool *stop);

/* İzleyici bu fonksiyonu kullanmaz; kapanıştan sonra güvenli sayım. */
size_t buffer_count(Buffer *buffer);

/* Yalnızca kontrollü deadlock deneyinde kullanılır. */
int buffer_deadlock_probe(Buffer *first, Buffer *second, size_t thread_id,
                          atomic_uint *ready, const atomic_bool *stop);

#endif
