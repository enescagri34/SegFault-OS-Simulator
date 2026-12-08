#ifndef LOGGER_H
#define LOGGER_H

/* Loglama sistemini başlatır */
int logger_init(const char *file_path);

/* Zaman bilgisiyle birlikte olay kaydeder */
void logger_log(const char *thread_name,
                const char *format, ...);

/* Loglama sistemini kapatır */
void logger_close(void);

#endif