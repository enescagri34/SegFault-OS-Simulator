#ifndef CONFIG_H
#define CONFIG_H

#include "common/types.h"

/* Yapılandırma dosyasını okur */
int config_load(const char *file_path,
                SimulationConfig *config);

/* Yapılandırmanın geçerliliğini kontrol eder */
int config_validate(const SimulationConfig *config);

/* Yapılandırma için ayrılan belleği serbest bırakır */
void config_free(SimulationConfig *config);

#endif
