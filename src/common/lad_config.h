#ifndef LAD_CONFIG_H
#define LAD_CONFIG_H

#include "common/lad_types.h"

LadSharedState* lad_shmem_open(void** out_handle);
void            lad_shmem_close(LadSharedState* st, void* handle);

void lad_config_load(LadSharedState* st);
void lad_config_save(const LadSharedState* st);

#endif /* LAD_CONFIG_H */
