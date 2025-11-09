#include "metadata.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <pthread.h>
#include <sys/mman.h>
#include <commons/config.h>
#include <commons/bitarray.h>

// Implementaciones movidas desde fs.c

bool establecer_block_en_metadata(const char *fileName, const char *tagName, int logical_idx, int phys_idx)
{
    if (!fileName || !tagName || logical_idx < 0)
        return false;

    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);
    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "establecer_block_en_metadata: no se pudo abrir %s", path_meta);
        return false;
    }

    char **blocks = config_get_array_value(meta, "BLOCKS");
    int blocks_count = 0;
    if (blocks)
    {
        while (blocks[blocks_count] != NULL) blocks_count++;
    }
    else
    {
        log_error(storage_logger, "establecer_block_en_metadata: BLOCKS ausente en %s", path_meta);
        config_destroy(meta);
        return false;
    }

    if (logical_idx >= blocks_count)
    {
        log_error(storage_logger, "establecer_block_en_metadata: logical_idx fuera de rango (%d >= %d) %s", logical_idx, blocks_count, path_meta);
        config_destroy(meta);
        return false;
    }

    // construir nueva cadena BLOCKS
    int buf_sz = (blocks_count + 2) * 16;
    char *new_blocks = malloc(buf_sz);
    if (!new_blocks)
    {
        log_error(storage_logger, "establecer_block_en_metadata: malloc fallo");
        config_destroy(meta);
        return false;
    }
    int pos = 0;
    pos += snprintf(new_blocks + pos, buf_sz - pos, "[");
    for (int i = 0; i < blocks_count; i++)
    {
        if (i == logical_idx)
            pos += snprintf(new_blocks + pos, buf_sz - pos, "%d", phys_idx);
        else
            pos += snprintf(new_blocks + pos, buf_sz - pos, "%s", blocks[i]);

        if (i < blocks_count - 1)
            pos += snprintf(new_blocks + pos, buf_sz - pos, ",");
    }
    pos += snprintf(new_blocks + pos, buf_sz - pos, "]");

    config_set_value(meta, "BLOCKS", new_blocks);
    config_save(meta);

    free(new_blocks);
    config_destroy(meta);
    return true;
}

void liberar_bitmap_si_no_hay_referencias(int phys_idx)
{
    if (phys_idx < 0) return;

    char phys_path[PATH_MAX];
    snprintf(phys_path, sizeof(phys_path), "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, phys_idx);

    struct stat st;
    if (stat(phys_path, &st) != 0)
    {
        log_warning(storage_logger, "liberar_bitmap_si_no_hay_referencias: stat fallo para %s: %s", phys_path, strerror(errno));
        return;
    }

    // Si sólo existe el enlace físico (st_nlink == 1) no hay enlaces lógicos
    if (st.st_nlink != 1)
    {
        // Hay al menos otro hardlink además del físico; no se puede liberar
        return;
    }

    // Double-check bajo mutex: asegurarnos que sigue sin referencias antes de limpiar el bitmap
    if (g_bitmap == NULL || g_bitmap_mem == NULL)
        return;

    pthread_mutex_lock(&g_bitmap_mutex);
    // Re-stat para confirmar
    if (stat(phys_path, &st) == 0 && st.st_nlink == 1)
    {
        if (phys_idx >= 0 && phys_idx < (FS_SIZE / BLOCK_SIZE))
        {
            bitarray_clean_bit(g_bitmap, phys_idx);
            if (g_bitmap_mem && g_tamanio_bitmap > 0)
                msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC);
            log_info(storage_logger, "liberar_bitmap_si_no_hay_referencias: liberado bitmap para phys %d", phys_idx);
        }
    }
    pthread_mutex_unlock(&g_bitmap_mutex);
}
