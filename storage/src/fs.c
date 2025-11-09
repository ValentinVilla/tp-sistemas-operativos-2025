#include "fs.h"
#include <fcntl.h>
#include <commons/bitarray.h>
#include <pthread.h>
#include <sys/mman.h>
#include "metadata.h"

// bitmap globales [ERROR] 15:15:14:874 Storage/(3207:3207): ##1 - escribir_file_tag: no hay bloques fisicos libres para COW(definidos en fs_init.c)
extern t_bitarray* g_bitmap;
extern void* g_bitmap_mem;
extern int g_tamanio_bitmap;
extern pthread_mutex_t g_bitmap_mutex;

// forward declaration
static bool buscar_fisico_por_logico(const char *logical_path, char *out_physical, size_t out_len);

// Debug function: muestra bloques logicos y mapping a fisicos, y el bitmap vertical
void debug_mostrar_info_bloques(void)
{
    char files_dir[PATH_MAX];
    snprintf(files_dir, sizeof(files_dir), "%s/files", PUNTO_MONTAJE);

    DIR *d_files = opendir(files_dir);
    if (!d_files)
    {
        log_error(storage_logger, "debug_mostrar_info_bloques: no se pudo abrir %s", files_dir);
        return;
    }

    int max_blocks = 0;
    if (BLOCK_SIZE > 0)
        max_blocks = FS_SIZE / BLOCK_SIZE;

    // mapping: for each physical index, a dynamically built string listing logicals
    char **mapping = calloc(max_blocks > 0 ? max_blocks : 1, sizeof(char *));

    log_info(storage_logger, "Debug: mostrando mapping logical->physical");

    struct dirent *ent_file;
    while ((ent_file = readdir(d_files)) != NULL)
    {
        if (strcmp(ent_file->d_name, ".") == 0 || strcmp(ent_file->d_name, "..") == 0)
            continue;

        char file_path[PATH_MAX];
        snprintf(file_path, sizeof(file_path), "%s/%s", files_dir, ent_file->d_name);

        struct stat st_file;
        if (stat(file_path, &st_file) != 0 || !S_ISDIR(st_file.st_mode))
            continue;

        DIR *d_tags = opendir(file_path);
        if (!d_tags)
            continue;

        struct dirent *ent_tag;
        while ((ent_tag = readdir(d_tags)) != NULL)
        {
            if (strcmp(ent_tag->d_name, ".") == 0 || strcmp(ent_tag->d_name, "..") == 0)
                continue;

            char tag_path[PATH_MAX];
            snprintf(tag_path, sizeof(tag_path), "%s/%s", file_path, ent_tag->d_name);

            struct stat st_tag;
            if (stat(tag_path, &st_tag) != 0 || !S_ISDIR(st_tag.st_mode))
                continue;

            char logical_dir[PATH_MAX];
            snprintf(logical_dir, sizeof(logical_dir), "%s/logical_blocks", tag_path);
            DIR *d_logical = opendir(logical_dir);
            if (!d_logical)
                continue;

            struct dirent *ent_log;
            while ((ent_log = readdir(d_logical)) != NULL)
            {
                if (strcmp(ent_log->d_name, ".") == 0 || strcmp(ent_log->d_name, "..") == 0)
                    continue;

                char logical_path[PATH_MAX];
                snprintf(logical_path, sizeof(logical_path), "%s/%s", logical_dir, ent_log->d_name);

                struct stat st_logical;
                if (stat(logical_path, &st_logical) != 0 || !S_ISREG(st_logical.st_mode))
                {
                    // could be DT_UNKNOWN; still try
                }

                char phys_path[PATH_MAX];
                bool found_phys = buscar_fisico_por_logico(logical_path, phys_path, sizeof(phys_path));

                int phys_idx = -1;
                if (found_phys)
                {
                    char *p = strrchr(phys_path, '/');
                    if (p)
                        sscanf(p + 1, "block%04d.dat", &phys_idx);
                }

                // print mapping line
                if (found_phys && phys_idx >= 0)
                {
                    log_info(storage_logger, "Mapping: %s:%s/%s -> %s (phys=%04d)", ent_file->d_name, ent_tag->d_name, ent_log->d_name, phys_path, phys_idx);

                    // append to mapping[phys_idx]
                    char entry_label[512];
                    snprintf(entry_label, sizeof(entry_label), "%s:%s/%s", ent_file->d_name, ent_tag->d_name, ent_log->d_name);

                    if (phys_idx >= 0 && phys_idx < max_blocks)
                    {
                        if (mapping[phys_idx] == NULL)
                        {
                            mapping[phys_idx] = strdup(entry_label);
                        }
                        else
                        {
                            size_t cur = strlen(mapping[phys_idx]);
                            size_t need = cur + 1 + strlen(entry_label) + 1;
                            mapping[phys_idx] = realloc(mapping[phys_idx], need);
                            strcat(mapping[phys_idx], ",");
                            strcat(mapping[phys_idx], entry_label);
                        }
                    }
                }
                else
                {
                    log_warning(storage_logger, "Mapping missing physical for %s/%s/%s", ent_file->d_name, ent_tag->d_name, ent_log->d_name);
                }
            }
            closedir(d_logical);
        }
        closedir(d_tags);
    }

    closedir(d_files);

    // Mostrar bitmap vertical con mapeos
    log_info(storage_logger, "Debug: mostrando bitmap y asignaciones fisico->logico");

    if (max_blocks <= 0)
    {
        log_info(storage_logger, "No hay bloques (FS_SIZE=%d, BLOCK_SIZE=%d)", FS_SIZE, BLOCK_SIZE);
    }

    for (int i = 0; i < max_blocks; i++)
    {
        int bit = 0;
        if (g_bitmap != NULL && g_bitmap_mem != NULL)
        {
            pthread_mutex_lock(&g_bitmap_mutex);
            bit = bitarray_test_bit(g_bitmap, i) ? 1 : 0;
            pthread_mutex_unlock(&g_bitmap_mutex);
        }

        log_info(storage_logger, "Block %04d: %d -> %s", i, bit, (mapping[i] ? mapping[i] : "(none)"));
    }

    // free mapping
    for (int i = 0; i < (max_blocks > 0 ? max_blocks : 1); i++)
        if (mapping[i]) free(mapping[i]);
    free(mapping);
    
}

// Funcion para mostrar por consola los archivos y sus tags
void listar_archivos_y_tags()
{
    DIR *dir_files, *dir_archivo;
    struct dirent *entry_file, *entry_tag;

    char base_path[PATH_MAX];
    snprintf(base_path, sizeof(base_path), "%s/files", PUNTO_MONTAJE);

    dir_files = opendir(base_path);
    if (!dir_files)
    {
        printf("No se pudo abrir el directorio %s\n", base_path);
        return;
    }

    while ((entry_file = readdir(dir_files)) != NULL)
    {
        if (entry_file->d_type == DT_DIR && strcmp(entry_file->d_name, ".") != 0 && strcmp(entry_file->d_name, "..") != 0)
        {
            printf("Archivo: %s\n", entry_file->d_name);

            char path_archivo[PATH_MAX];
            snprintf(path_archivo, sizeof(path_archivo), "%s/%s", base_path, entry_file->d_name);

            dir_archivo = opendir(path_archivo);
            if (dir_archivo)
            {
                while ((entry_tag = readdir(dir_archivo)) != NULL)
                {
                    if (entry_tag->d_type == DT_DIR && strcmp(entry_tag->d_name, ".") != 0 && strcmp(entry_tag->d_name, "..") != 0)
                    {
                        printf("  Tag: %s\n", entry_tag->d_name);
                    }
                }
                closedir(dir_archivo);
            }
        }
    }
    closedir(dir_files);
}

bool existe_archivo(char *file, char *tag)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/files/%s/%s", PUNTO_MONTAJE, file, tag);

    if (access(path, F_OK) == 0)
    {
        return true;
    }
    else
    {
        return false;
    }
}

// Comprueba si el estado del metadata.config del Tag coincide con el estado_esperado.
// Devuelve true si coincide exactamente, false en cualquier otro caso (incluye metadata inexistente o clave ausente).
bool estado_tag_es(const char *fileName, const char *tagName, const char *estado_esperado)
{
    if (!fileName || !tagName || !estado_esperado)
    {
        log_error(storage_logger, "estado_tag_es: argumentos NULL");
        return false;
    }

    char path_meta[PATH_MAX];
    int needed = snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);
    if (needed < 0 || (size_t)needed >= sizeof(path_meta))
    {
        log_error(storage_logger, "estado_tag_es: path truncado o error al construir ruta de metadata");
        return false;
    }

    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "No se pudo abrir el metadata: %s", path_meta);
        return false;
    }

    const char *estado = config_get_string_value(meta, "ESTADO");
    if (!estado)
    {
        log_error(storage_logger, "Clave ESTADO ausente en metadata: %s", path_meta);
        config_destroy(meta);
        return false;
    }

    bool igual = (strcmp(estado, estado_esperado) == 0);

    if (!igual)
        log_info(storage_logger, "estado_tag_es: estado actual '%s' != esperado '%s' (%s)", estado, estado_esperado, path_meta);

    config_destroy(meta);
    return igual;
}


static bool crear_directorio_recursivo(const char *path)
{
    char tmp[PATH_MAX];
    char *p = NULL;
    size_t len;

    if (!path || strlen(path) == 0)
        return false;

    snprintf(tmp, sizeof(tmp), "%s", path);
    len = strlen(tmp);
    if (tmp[len - 1] == '/')
        tmp[len - 1] = '\0';

    for (p = tmp + 1; *p; p++)
    {
        if (*p == '/')
        {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0)
            {
                if (errno != EEXIST)
                    return false;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0)
    {
        if (errno != EEXIST)
            return false;
    }
    return true;
}

// Funcion para escribir un bloque fisico completo
// Ahora siempre escribe TODO el bloque; `data` debe apuntar a un buffer
// de al menos BLOCK_SIZE bytes con el contenido completo del bloque.
bool modificar_bloque_fisico(int blockNumber, const char *data)
{
    if (blockNumber < 0 || blockNumber >= (FS_SIZE / BLOCK_SIZE))
    {
        fprintf(stderr, "Número de bloque inválido: %d\n", blockNumber);
        return false;
    }

    if (!data)
    {
        fprintf(stderr, "modificar_bloque_fisico: data NULL\n");
        return false;
    }

    // Construir cadena con formato blockXXXX.dat (rellenando con ceros a la izquierda)
    char nombre_bloque[16];
    int written = snprintf(nombre_bloque, sizeof(nombre_bloque), "block%04d.dat", blockNumber);
    if (written < 0 || written >= (int)sizeof(nombre_bloque))
    {
        fprintf(stderr, "Error construyendo nombre de bloque para %d\n", blockNumber);
        return false;
    }

    // Construir la ruta completa del archivo
    char ruta_bloque[PATH_MAX];
    snprintf(ruta_bloque, sizeof(ruta_bloque), "%s/physical_blocks/%s", PUNTO_MONTAJE, nombre_bloque);

    // Abrir el archivo en modo lectura/escritura binaria
    FILE *bloque = fopen(ruta_bloque, "r+b");
    if (!bloque)
    {
        perror("Error abriendo el archivo del bloque");
        return false;
    }

    // Escribir TODO el bloque desde el inicio
    if (fseek(bloque, 0, SEEK_SET) != 0)
    {
        perror("Error posicionando al inicio del bloque");
        fclose(bloque);
        return false;
    }

    size_t bytesEscritos = fwrite(data, 1, BLOCK_SIZE, bloque);
    if (bytesEscritos != (size_t)BLOCK_SIZE)
    {
        fprintf(stderr, "Error escribiendo datos en el bloque: se escribieron %zu bytes de %d\n", bytesEscritos, BLOCK_SIZE);
        fclose(bloque);
        return false;
    }

    fflush(bloque);
    fclose(bloque);
    return true;
}

bool crear_archivo_en_files(int query_id, const char *fileName, const char *tagName)
{
    if (!fileName || !tagName)
    {
        log_error(storage_logger, "##%d - Error: fileName o tagName es NULL", query_id);
        return false;
    }

    // Validar si el File:Tag ya existe
    char path_tag[PATH_MAX];
    snprintf(path_tag, sizeof(path_tag), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagName);

    if (access(path_tag, F_OK) == 0)
    {
        log_error(storage_logger, "##%d - Error: File:Tag %s:%s ya existe", query_id, fileName, tagName);
        return false;
    }

    char dirbase[PATH_MAX];
    char dirdoc[PATH_MAX];
    char filepath[PATH_MAX];

    // PUNTO_MONTAJE/files/<fileName>
    snprintf(dirbase, sizeof(dirbase), "%s/files/%s", PUNTO_MONTAJE, fileName);
    if (!crear_directorio_recursivo(dirbase))
    {
        log_error(storage_logger, "##%d - Error creando directorio %s", query_id, dirbase);
        return false;
    }

    // PUNTO_MONTAJE/files/<fileName>/<tagName>
    snprintf(dirdoc, sizeof(dirdoc), "%s/%s", dirbase, tagName);
    if (!crear_directorio_recursivo(dirdoc))
    {
        log_error(storage_logger, "##%d - Error creando directorio %s", query_id, dirdoc);
        return false;
    }

    // PUNTO_MONTAJE/files/<fileName>/<tagName>/logical_blocks
    snprintf(filepath, sizeof(filepath), "%s/logical_blocks", dirdoc);

    if(!crear_directorio_recursivo(filepath))
    {
        log_error(storage_logger, "##%d - Error creando el directorio logical_blocks: %s", query_id, filepath);
        return false;
    }

    // creacion de metadata
    char meta_path[PATH_MAX];
    snprintf(meta_path, sizeof(meta_path), "%s/metadata.config", dirdoc);

    FILE *meta = fopen(meta_path, "w");
    if (!meta)
    {
        log_error(storage_logger, "##%d - Error creando metadata: %s", query_id, meta_path);
        return false;
    }
    fprintf(meta, "TAMANIO=0\n");
    fprintf(meta, "BLOCKS=[]\n");
    fprintf(meta, "ESTADO=WORK_IN_PROGRESS\n");
    fclose(meta);

    log_info(storage_logger, "##%d - File Creado %s:%s", query_id, fileName, tagName);

    return true;
}

// Helpers for escribir_file_tag
static bool copiar_contenido_archivo(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY);
    if (in < 0)
        return false;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (out < 0)
    {
        close(in);
        return false;
    }
    char buf[4096];
    ssize_t r;
    while ((r = read(in, buf, sizeof(buf))) > 0)
    {
        ssize_t w = write(out, buf, r);
        if (w != r)
        {
            close(in);
            close(out);
            return false;
        }
    }
    // pad to BLOCK_SIZE if needed
    struct stat st;
    if (fstat(in, &st) == 0)
    {
        if (st.st_size < BLOCK_SIZE)
        {
            size_t pad = BLOCK_SIZE - st.st_size;
            char zero = 0;
            for (size_t i = 0; i < pad; i++)
            {
                if (write(out, &zero, 1) != 1)
                {
                    close(in);
                    close(out);
                    return false;
                }
            }
        }
    }
    close(in);
    close(out);
    return true;
}

// encuentra el archivo fisico en physical_blocks que corresponde al archivo logico (por inodo)
static bool buscar_fisico_por_logico(const char *logical_path, char *out_physical, size_t out_len)
{
    struct stat st_log;
    if (stat(logical_path, &st_log) != 0)
        return false;

    char phys_dir[PATH_MAX];
    snprintf(phys_dir, sizeof(phys_dir), "%s/physical_blocks", PUNTO_MONTAJE);
    DIR *d = opendir(phys_dir);
    if (!d)
        return false;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL)
    {
        if (ent->d_type != DT_REG && ent->d_type != DT_LNK && ent->d_type != DT_UNKNOWN)
            continue;
        char candidate[PATH_MAX];
        snprintf(candidate, sizeof(candidate), "%s/%s", phys_dir, ent->d_name);
        struct stat st;
        if (stat(candidate, &st) != 0)
            continue;
            if (st.st_ino == st_log.st_ino && st.st_dev == st_log.st_dev)
        {
            strncpy(out_physical, candidate, out_len);
            out_physical[out_len - 1] = '\0';
            closedir(d);
            return true;
        }
    }
    closedir(d);
    return false;
}

// busca un indice libre para un nuevo bloque fisico (archivo que no exista)
static bool buscar_indice_fisico_libre(int *out_index)
{
    int max_blocks = FS_SIZE / BLOCK_SIZE;

    // If bitmap is available, use it.
    if (g_bitmap != NULL && g_bitmap_mem != NULL)
    {
        // Lock bitmap while we inspect and modify it
        pthread_mutex_lock(&g_bitmap_mutex);

        // build string representation before
        char before[max_blocks + 1];
        for (int i = 0; i < max_blocks; i++)
            before[i] = bitarray_test_bit(g_bitmap, i) ? '1' : '0';
        before[max_blocks] = '\0';
    log_info(storage_logger, "Bitmap before allocation: %s", before);

        int found = -1;
        for (int i = 0; i < max_blocks; i++)
        {
            if (!bitarray_test_bit(g_bitmap, i))
            {
                bitarray_set_bit(g_bitmap, i);
                found = i;
                break;
            }
        }

        // sync the mmap to disk
        if (g_bitmap_mem && g_tamanio_bitmap > 0)
        {
            msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC);
        }

        // build string after
        if (found >= 0)
        {
            char after[max_blocks + 1];
            for (int i = 0; i < max_blocks; i++)
                after[i] = bitarray_test_bit(g_bitmap, i) ? '1' : '0';
            after[max_blocks] = '\0';
            log_info(storage_logger, "Bitmap after allocation: %s (allocated=%d)", after, found);
            *out_index = found;
            pthread_mutex_unlock(&g_bitmap_mutex);
            return true;
        }

        pthread_mutex_unlock(&g_bitmap_mutex);
        return false;
    }

    // Fallback: simple filesystem scan (if bitmap not available)
    char path[PATH_MAX];
    for (int i = 0; i < max_blocks; i++)
    {
        snprintf(path, sizeof(path), "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, i);
        if (access(path, F_OK) != 0)
        {
            *out_index = i;
            return true;
        }
    }
    return false;
}

// TODO: Que al asignarle un bloque fisico nuevo al file:tag, lo agregue en blocks del metadata.config dentro del file:tag y que desasigne el que fue desasignado. metadata.config. Campo BLOCKS=[x,y,z...]. x, y, z son enteros. Revisar que tipo

// Escribe contenido en file:tag manejando COW si es necesario
bool escribir_file_tag(int query_id, const char* fileName, const char* tagName, int logical_block_index, const char* contenido)
{
    if (!fileName || !tagName || !contenido)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: argumentos invalidos", query_id);
        return false;
    }

    // 1) validar estado
    if (estado_tag_es(fileName, tagName, "COMMITED"))
    {
        log_error(storage_logger, "##%d - escribir_file_tag: intento de escribir en %s:%s con ESTADO=COMMITED", query_id, fileName, tagName);
        return false;
    }

    // 2) validar que el bloque lógico exista y que el contenido tenga tamaño BLOCK_SIZE
    if (logical_block_index < 0)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: logical_block_index invalido %d", query_id, logical_block_index);
        return false;
    }

    // construir path al hardlink lógico: .../files/<fileName>/<tagName>/logical_blocks/000000.dat
    char logical_path[PATH_MAX];
    snprintf(logical_path, sizeof(logical_path), "%s/files/%s/%s/logical_blocks/%06d.dat", PUNTO_MONTAJE, fileName, tagName, logical_block_index);

    // abrir el hardlink lógico
    FILE *blk = fopen(logical_path, "r+");
    if (!blk)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: no se pudo abrir bloque lógico %s: %s", query_id, logical_path, strerror(errno));
        return false;
    }

    // No recibimos longitud por parámetro: se asume BLOCK_SIZE

    struct stat st_log;
    if (stat(logical_path, &st_log) != 0)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: stat sobre %s fallo: %s", query_id, logical_path, strerror(errno));
        fclose(blk);
        return false;
    }

    // determinar si hacer COW: si otro file:tag referencia este físico
    bool needs_cow = (st_log.st_nlink > 2);
    log_debug(storage_logger, "##%d - escribir_file_tag: st_nlink=%ld -> needs_cow=%s for %s", query_id, (long)st_log.st_nlink, needs_cow ? "YES" : "NO", logical_path);

    if (needs_cow)
    {
        // buscar archivo fisico origen
        char phys_src[PATH_MAX];
        if (!buscar_fisico_por_logico(logical_path, phys_src, sizeof(phys_src)))
        {
            log_error(storage_logger, "##%d - escribir_file_tag: no encontre fisico para %s", query_id, logical_path);
            fclose(blk);
            return false;
        }

        // Loggear si el físico tiene más de 1 hardlink (compartido)
        struct stat st_phys;
        int old_phys_idx = -1;
        char *pp_tmp = strrchr(phys_src, '/');
        if (pp_tmp) pp_tmp++;
        if (pp_tmp)
        {
            if (sscanf(pp_tmp, "block%04d.dat", &old_phys_idx) != 1)
                sscanf(pp_tmp, "%d", &old_phys_idx);
        }
        if (stat(phys_src, &st_phys) == 0)
        {
            if (st_phys.st_nlink > 1)
            {
                log_info(storage_logger, "##%d - escribir_file_tag: bloque fisico %s (phys=%d) tiene %ld enlaces; se realizará COW y se reemplazará el hardlink lógico %s (logical=%d)",
                         query_id, phys_src, old_phys_idx, (long)st_phys.st_nlink, logical_path, logical_block_index);
            }
        }

        // elegir nuevo indice fisico libre
        int new_idx;
        if (!buscar_indice_fisico_libre(&new_idx))
        {
            log_error(storage_logger, "##%d - escribir_file_tag: no hay bloques fisicos libres para COW", query_id);
            fclose(blk);
            return false;
        }

        // copiar contenido completo del fisico origen al nuevo fisico
        char phys_dst[PATH_MAX];
        snprintf(phys_dst, sizeof(phys_dst), "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, new_idx);
        if (!copiar_contenido_archivo(phys_src, phys_dst))
        {
            log_error(storage_logger, "##%d - escribir_file_tag: fallo copiando %s -> %s", query_id, phys_src, phys_dst);
            fclose(blk);
            return false;
        }

        // escribir TODO el bloque en el nuevo físico
        if (!modificar_bloque_fisico(new_idx, contenido))
        {
            log_error(storage_logger, "##%d - escribir_file_tag: error escribiendo bloque completo en phys %d", query_id, new_idx);
            fclose(blk);
            return false;
        }

        // reemplazar el hardlink lógico para que apunte al nuevo físico
        fclose(blk);
        if (remove(logical_path) != 0)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: no pude eliminar %s antes de linkear: %s", query_id, logical_path, strerror(errno));
            return false;
        }
        if (link(phys_dst, logical_path) != 0)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: link(%s -> %s) fallo: %s", query_id, phys_dst, logical_path, strerror(errno));
            return false;
        }

        // Actualizar metadata: asignar nuevo bloque en BLOCKS y liberar el antiguo si queda sin referencias
        {
            int logical_idx = logical_block_index;

            int old_phys_idx = -1;
            char *pp = strrchr(phys_src, '/');
            if (pp) pp++;
            if (pp)
            {
                if (sscanf(pp, "block%04d.dat", &old_phys_idx) != 1)
                    sscanf(pp, "%d", &old_phys_idx);
            }

            if (!establecer_block_en_metadata(fileName, tagName, logical_idx, new_idx))
            {
                log_error(storage_logger, "##%d - escribir_file_tag: fallo actualizando metadata BLOCKS %s:%s (logical=%d -> phys=%d)", query_id, fileName, tagName, logical_idx, new_idx);
                return false;
            }

            liberar_bitmap_si_no_hay_referencias(old_phys_idx);
        }

        log_info(storage_logger, "##%d - escribir_file_tag: COW realizado %s -> %s (phys=%d)", query_id, phys_src, phys_dst, new_idx);
    }
    else
    {
        // escribir directamente TODO el bloque en el archivo lógico (que apunta al físico)
        if (fseek(blk, 0, SEEK_SET) != 0)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: fseek fallo en %s: %s", query_id, logical_path, strerror(errno));
            fclose(blk);
            return false;
        }
        size_t w = fwrite(contenido, 1, BLOCK_SIZE, blk);
        if (w != (size_t)BLOCK_SIZE)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: fwrite error en %s: %s", query_id, logical_path, strerror(errno));
            fclose(blk);
            return false;
        }
        fflush(blk);
        fclose(blk);
    }
    log_info(storage_logger, "##%d - escribir_file_tag: escrito %d bytes en %s:%s bloque_logico=%d", query_id, BLOCK_SIZE, fileName, tagName, logical_block_index);
    return true;
}

// FUNCION TRUNCAR

bool truncar_file_tag(int query_id, const char *fileName, const char *tagName, int nuevo_tamanio)
{

    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);

    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "No se pudo abrir el metadata: %s", path_meta);
        return false;
    }

    int tamanio_actual = config_get_int_value(meta, "TAMANIO");
    char **bloques_actuales = config_get_array_value(meta, "BLOCKS");

    int bloques_actuales_count = 0;
    if (bloques_actuales != NULL)
    {
        int i = 0;
        while (bloques_actuales[i] != NULL)
        {
            bloques_actuales_count++;
            i++;
        }
    }
    else
    {
        log_error(storage_logger, "El campo BLOCKS del metadata esta vacio o no existe");
    }

    int bloques_necesarios = ceil((double)nuevo_tamanio / (double)BLOCK_SIZE); // ceil redondea para arriba

    log_info(storage_logger, "Truncando %s:%s → tamaño actual %d bytes, nuevo %d bytes (%d → %d bloques)", fileName, tagName, tamanio_actual, nuevo_tamanio, bloques_actuales_count, bloques_necesarios);

    // ruta logical blocks
    char path_logical[PATH_MAX];
    snprintf(path_logical, sizeof(path_logical),
             "%s/files/%s/%s/logical_blocks", PUNTO_MONTAJE, fileName, tagName);

    // Crear la carpeta si no existe (no pasa nada si ya existe)
    if (mkdir(path_logical, 0777) == -1 && errno != EEXIST)
    {
        log_error(storage_logger, "No se pudo crear el directorio %s", path_logical);
        config_destroy(meta);
        return false;
    }

    // si hay que agrandar
    if (bloques_necesarios > bloques_actuales_count)
    {
        for (int i = bloques_actuales_count; i < bloques_necesarios; i++)
        {
            char path_logico[PATH_MAX];
            char path_fisico[PATH_MAX];

            snprintf(path_logico, sizeof(path_logico), "%s/%06d.dat", path_logical, i);
            snprintf(path_fisico, sizeof(path_fisico), "%s/physical_blocks/block0000.dat", PUNTO_MONTAJE); // Todos apuntan a físico 0

            if (link(path_fisico, path_logico) == -1) // ESTA ASI HASTA IMPLEMENTAR BITMAP
            {
                log_error(storage_logger, "Error creando hard link %s → %s: %s",
                          path_fisico, path_logico, strerror(errno));
                config_destroy(meta);
                return false;
            }
            log_info(storage_logger, "Se agregó bloque lógico %06d → físico 0", i);
        }
    }

    // si hay que achicar
    if (bloques_necesarios < bloques_actuales_count)
    {
        for (int i = bloques_actuales_count - 1; i >= bloques_necesarios; i--)
        {
            char path_logico[PATH_MAX];
            snprintf(path_logico, sizeof(path_logico), "%s/%06d.dat", path_logical, i);

            if (remove(path_logico) == 0)
                log_info(storage_logger, "Se elimino bloque logico %06d", i);
            else
                log_error(storage_logger, "Error al eliminar bloque logico %06d: %s", i, strerror(errno));
        }
    }

    // actualizar el metadata
    char tamanio_str[32];
    sprintf(tamanio_str, "%d", nuevo_tamanio);

    // armar la cadena BLOCKS=[0,0,0,...] a mano
    char new_blocks_str[1024]; // tratar de imprementarlo dinamico
    int pos = 0;

    pos += sprintf(new_blocks_str + pos, "[");
    for (int i = 0; i < bloques_necesarios; i++)
    {
        pos += sprintf(new_blocks_str + pos, "0");
        if (i < bloques_necesarios - 1)
            pos += sprintf(new_blocks_str + pos, ",");
    }
    pos += sprintf(new_blocks_str + pos, "]");

    config_set_value(meta, "TAMANIO", tamanio_str);
    config_set_value(meta, "BLOCKS", new_blocks_str);

    config_save(meta);
    config_destroy(meta);

    log_info(storage_logger, "##%d - File Truncado %s:%s - Tamaño: %d", query_id, fileName, tagName, nuevo_tamanio);

    return true;
}

bool crear_tag(int query_id, const char *fileName, const char *tagOrigen, const char *tagDestino)
{

    // verifico que exista el path del tag origen
    char path_origen[PATH_MAX];
    snprintf(path_origen, sizeof(path_origen), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagOrigen);

    if (access(path_origen, F_OK) != 0)
    {
        log_error(storage_logger, "El tag de origen no existe: %s", path_origen);
        return false;
    }

    // creo el directorio del tag destino
    char path_destino[PATH_MAX];
    snprintf(path_destino, sizeof(path_destino),
             "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagDestino);

    if (mkdir(path_destino, 0777) == -1)
    {
        if (errno == EEXIST)
        {
            log_error(storage_logger, "El tag destino ya existe: %s", path_destino);
            return false;
        }
        else
        {
            log_error(storage_logger, "Error creando el directorio destino: %s", strerror(errno));
            return false;
        }
    }

    log_info(storage_logger, "Directorio destino creado correctamente: %s", path_destino);

    // busco el path de la metadata y copiamos los valores del metadata en la estructura de metadata
    metadata_t metadata_origen;

    char path_meta_origen[PATH_MAX];
    snprintf(path_meta_origen, sizeof(path_meta_origen), "%s/metadata.config", path_origen);

    t_config *meta = config_create(path_meta_origen);
    if (!meta)
    {
        log_error(storage_logger, "No se pudo abrir el metadata del tag origen: %s", path_meta_origen);
        return false;
    }

    // aca copiamos los valores
    metadata_origen.tamanio = config_get_int_value(meta, "TAMANIO");

    strcpy(metadata_origen.estado, config_get_string_value(meta, "ESTADO"));

    metadata_origen.blocks = config_get_array_value(meta, "BLOCKS");

    config_destroy(meta);

    // armamos el path destino
    char path_meta_destino[PATH_MAX];
    snprintf(path_meta_destino, sizeof(path_meta_destino), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagDestino);

    // crreamos el archivo nuevo de metadata
    FILE *meta_destino = fopen(path_meta_destino, "w");
    if (!meta_destino)
    {
        log_error(storage_logger, "No se pudo crear el metadata destino: %s", path_meta_destino);
        return false;
    }

    // escribimos en archivo
    fprintf(meta_destino, "TAMANIO=%d\n", metadata_origen.tamanio);
    fprintf(meta_destino, "BLOCKS=[");

    for (int i = 0; metadata_origen.blocks[i] != NULL; i++)
    {
        fprintf(meta_destino, "%s", metadata_origen.blocks[i]);
        if (metadata_origen.blocks[i + 1] != NULL)
            fprintf(meta_destino, ",");
    }

    fprintf(meta_destino, "]\n");
    fprintf(meta_destino, "ESTADO=WORK_IN_PROGRESS\n");
    fclose(meta_destino);

    // Crear directorio logical_blocks en el Tag destino
    char path_logical_destino[PATH_MAX];
    snprintf(path_logical_destino, sizeof(path_logical_destino), "%s/logical_blocks", path_destino);

    if (mkdir(path_logical_destino, 0777) == -1)
    {
        log_error(storage_logger, "Error creando directorio logical_blocks: %s", strerror(errno));
        return false;
    }

    // Copiar todos los hard links del directorio logical_blocks origen
    char path_logical_origen[PATH_MAX];
    snprintf(path_logical_origen, sizeof(path_logical_origen), "%s/logical_blocks", path_origen);

    DIR *dir = opendir(path_logical_origen);
    if (!dir)
    {
        log_error(storage_logger, "Error abriendo directorio logical_blocks origen: %s", strerror(errno));
        return false;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        // Ignorar . y ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        // Path del archivo origen (hard link existente)
        char archivo_origen[PATH_MAX];
        snprintf(archivo_origen, sizeof(archivo_origen), "%s/%s", path_logical_origen, entry->d_name);

        // Path del archivo destino (nuevo hard link)
        char archivo_destino[PATH_MAX];
        snprintf(archivo_destino, sizeof(archivo_destino), "%s/%s", path_logical_destino, entry->d_name);

        // Crear hard link (link() apunta al mismo inodo)
        if (link(archivo_origen, archivo_destino) == -1)
        {
            log_error(storage_logger, "Error creando hard link %s -> %s: %s",
                      archivo_destino, archivo_origen, strerror(errno));
            closedir(dir);
            return false;
        }

        log_trace(storage_logger, "Hard link creado: %s", archivo_destino);
    }

    closedir(dir);

    log_info(storage_logger, "##%d - Tag creado %s:%s", query_id, fileName, tagDestino);
    return true;
}
