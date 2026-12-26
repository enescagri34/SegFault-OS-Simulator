#ifndef LOGGER_H
#define LOGGER_H

#include "common/types.h"

/* Loglama sistemini başlatır */
int logger_init(const char *file_path);

/* Kimliklerin logda P1/C1 ve A/B gibi gerçek adlarla görünmesini sağlar.
 * İş parçacıkları oluşturulmadan önce çağrılır; cfg, logger_close
 * çağrılana kadar geçerli kalmalıdır. */
void logger_set_names(const SimulationConfig *cfg);

/* İş parçacığının adını yazar (ad tanımlı değilse "T<kimlik>"). */
void logger_thread_name(size_t thread_id, char *out, size_t size);

/* Kaynağın adını yazar: "R0(A)" (ad tanımlı değilse "R0"). */
void logger_resource_name(size_t resource_id, char *out, size_t size);

/* Zaman bilgisiyle birlikte olay kaydeder */
void logger_log(const char *thread_name,
                const char *format, ...);

/* Loglama sistemini kapatır */
void logger_close(void);

#endif
