#ifndef METADATA_H
#define METADATA_H

#include "storage.h"
#include <commons/config.h>

// Establece el valor del bloque físico en la posición logical_idx dentro de BLOCKS del metadata del file:tag
bool establecer_block_en_metadata(const char *fileName, const char *tagName, int logical_idx, int phys_idx);

// Verifica si el bloque físico (por índice) NO tiene referencias lógicas
// y libera su bit en el bitmap en ese caso. Usa stat sobre el archivo físico
void liberar_bitmap_si_no_hay_referencias(int phys_idx);

#endif // METADATA_H
