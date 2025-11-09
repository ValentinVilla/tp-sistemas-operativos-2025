#include "fs.h"
#include <fcntl.h>
#include <commons/bitarray.h>
#include <pthread.h>
#include <sys/mman.h>

// bitmap globales [ERROR] 15:15:14:874 Storage/(3207:3207): ##1 - escribir_file_tag: no hay bloques fisicos libres para COW(definidos en fs_init.c)
extern t_bitarray* g_bitmap;
extern void* g_bitmap_mem;
extern int g_tamanio_bitmap;
extern pthread_mutex_t g_bitmap_mutex;

// forward declaration
static bool find_physical_for_logical(const char *logical_path, char *out_physical, size_t out_len);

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
                bool found_phys = find_physical_for_logical(logical_path, phys_path, sizeof(phys_path));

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

/*
retornos posibles (negativos):
 -1: argumentos invalidos (punteros nulos)
 -2: error al construir ruta (path truncado)
 -3: no se pudo abrir el metadata (archivo inexistente o inaccesible)
 -4: direccion base fuera de rango del tamanio del tag
 -5: bloque logico no existe (no hay archivo en logical_blocks con ese indice)
 -6: error abriendo el archivo del bloque
 -7: error posicionando el puntero en el archivo (fseek)
*/
int buscar_bloque_por_direccion(const char *fileName, const char *tagName, size_t direccionBase, const char *contenido, FILE **punteroArchivo, int *offset)
{
    if (!fileName || !tagName || !punteroArchivo || !offset)
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: argumentos invalidos");
        return -1;
    }

    log_info(storage_logger, "buscar_bloque_por_direccion: entrada file=%s tag=%s direccion=%zu", fileName, tagName, direccionBase);

    char path_meta[PATH_MAX];

    // escribimos en path_meta la ruta al metadata.config 
    int needed = snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);
    if (needed < 0 || (size_t)needed >= sizeof(path_meta))
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: path truncado o error al construir ruta metadata");
        return -2;
    }

    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: no se pudo abrir metadata %s", path_meta);
        return -3;
    }

    int tamanio = config_get_int_value(meta, "TAMANIO");
    if (tamanio < 0)
        tamanio = 0;

    // si la direccion base esta fuera del tamanio del archivo, es error
    if ((size_t)tamanio == 0 || direccionBase >= (size_t)tamanio)
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: direccion fuera de rango (direccion=%zu tamanio=%d) %s:%s", direccionBase, tamanio, fileName, tagName);
        config_destroy(meta);
        return -4;
    }

    // calcular bloque logico y offset dentro del bloque
    int bloque_logico = (int)(direccionBase / BLOCK_SIZE);
    int offset_interno = (int)(direccionBase % BLOCK_SIZE);

    // construir path al bloque logico
    char path_logical[PATH_MAX];
    needed = snprintf(path_logical, sizeof(path_logical), "%s/files/%s/%s/logical_blocks/%06d.dat", PUNTO_MONTAJE, fileName, tagName, bloque_logico);
    if (needed < 0 || (size_t)needed >= sizeof(path_logical))
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: path truncado al construir ruta bloque logico");
        config_destroy(meta);
        return -2;
    }

    if (access(path_logical, F_OK) != 0)
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: bloque logico no existe %s", path_logical);
        config_destroy(meta);
        return -5;
    }

    FILE *f = fopen(path_logical, "r+b");
    if (!f)
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: error abriendo archivo del bloque %s: %s", path_logical, strerror(errno));
        config_destroy(meta);
        return -6;
    }

    if (fseek(f, offset_interno, SEEK_SET) != 0)
    {
        log_error(storage_logger, "buscar_bloque_por_direccion: error posicionando puntero en %s: %s", path_logical, strerror(errno));
        fclose(f);
        config_destroy(meta);
        return -7;
    }

    // devolver resultados
    *punteroArchivo = f;
    *offset = offset_interno;

    log_info(storage_logger, "buscar_bloque_por_direccion: salida bloque=%d offset=%d file=%s", bloque_logico, offset_interno, path_logical);

    config_destroy(meta);
    return 0;
}

// retorna la cantidad de bytes restantes desde el archivo (file dentro de logical_blocks)
// y el offset indicado. devuelve valor >=0 con los bytes restantes, o negativo en error.
int espacio_restante_desde_bloque(FILE *f, int offset)
{
    if (!f)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: argumento file NULL");
        return -1;
    }
    if (offset < 0)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: offset invalido %d", offset);
        return -5;
    }

    int fd = fileno(f);
    if (fd == -1)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: fileno fallo: %s", strerror(errno));
        return -2;
    }

    char proc_path[64];
    snprintf(proc_path, sizeof(proc_path), "/proc/self/fd/%d", fd);

    char real_path[PATH_MAX];
    ssize_t r = readlink(proc_path, real_path, sizeof(real_path) - 1);
    if (r == -1)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: readlink fallo para fd %d: %s", fd, strerror(errno));
        return -2;
    }
    real_path[r] = '\0';

    char *p = strrchr(real_path, '/');
    if (!p)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: path invalido %s", real_path);
        return -3;
    }

    char filename[NAME_MAX + 1];
    strncpy(filename, p + 1, sizeof(filename));
    filename[sizeof(filename) - 1] = '\0';

    int bloque_idx = -1;
    if (sscanf(filename, "%6d.dat", &bloque_idx) != 1)
    {
        int tmp;
        if (sscanf(filename, "%d", &tmp) == 1)
            bloque_idx = tmp;
        else
        {
            log_error(storage_logger, "espacio_restante_desde_bloque: nombre de bloque no reconocido %s", filename);
            return -3;
        }
    }

    char dir_path[PATH_MAX];
    size_t base_len = (size_t)(p - real_path);
    if (base_len + 1 >= sizeof(dir_path))
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: path demasiado largo %s", real_path);
        return -2;
    }
    strncpy(dir_path, real_path, base_len);
    dir_path[base_len] = '\0';

    struct stat st;
    if (fstat(fd, &st) != 0)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: fstat fallo en %s: %s", real_path, strerror(errno));
        return -4;
    }
    off_t size_current = st.st_size;
    if (offset >= (int)size_current)
    {
        log_error(storage_logger, "espacio_restante_desde_bloque: offset (%d) >= tamaño archivo (%jd) %s", offset, size_current, real_path);
        return -5;
    }

    off_t total = (off_t)size_current - (off_t)offset;

    for (int i = bloque_idx + 1;; i++)
    {
        char next_path[PATH_MAX];
        int needed = snprintf(next_path, sizeof(next_path), "%s/%06d.dat", dir_path, i);
        if (needed < 0 || (size_t)needed >= sizeof(next_path))
        {
            log_error(storage_logger, "espacio_restante_desde_bloque: path truncado construyendo %s/%06d.dat", dir_path, i);
            break;
        }
        struct stat st2;
        if (stat(next_path, &st2) != 0)
        {
            if (errno == ENOENT)
                break;
            else
            {
                log_error(storage_logger, "espacio_restante_desde_bloque: stat fallo en %s: %s", next_path, strerror(errno));
                break;
            }
        }
        total += st2.st_size;
        if (total > INT_MAX)
        {
            total = INT_MAX;
            break;
        }
    }

    log_info(storage_logger, "espacio_restante_desde_bloque: archivo=%s bloque=%d offset=%d restante=%jd", real_path, bloque_idx, offset, total);

    return (int)total;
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

// Work in progress
// Funcion para modificar un unico bloque fisico
bool modificar_bloque_fisico(int blockNumber, const char *data, size_t dataSize, size_t byteStart, size_t length)
{
    if (blockNumber < 0 || blockNumber >= (FS_SIZE / BLOCK_SIZE))
    {
        fprintf(stderr, "Número de bloque inválido: %d\n", blockNumber);
        return false;
    }

    if (byteStart + length > BLOCK_SIZE)
    {
        fprintf(stderr, "El rango especificado excede el tamanio del bloque: %zu > %d\n", byteStart + length, BLOCK_SIZE);
        return false;
    }

    if (dataSize != length)
    {
        fprintf(stderr, "El tamanio de los datos no coincide con el rango especificado: %zu != %zu\n", dataSize, length);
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
    printf("Ruta completa del archivo a modificar: %s\n", ruta_bloque); // Agregado para depuración

    // Abrir el archivo en modo lectura/escritura binaria
    FILE *bloque = fopen(ruta_bloque, "r+b");
    if (!bloque)
    {
        perror("Error abriendo el archivo del bloque");
        return false;
    }

    // Mover el puntero del archivo a la posición especificada
    if (fseek(bloque, byteStart, SEEK_SET) != 0)
    {
        perror("Error moviendo el puntero del archivo");
        fclose(bloque);
        return false;
    }

    // Escribir los datos en el archivo
    size_t bytesEscritos = fwrite(data, 1, dataSize, bloque);
    if (bytesEscritos != dataSize)
    {
        fprintf(stderr, "Error escribiendo datos en el bloque: se escribieron %zu bytes de %zu\n", bytesEscritos, dataSize);
        fclose(bloque);
        return false;
    }

    fclose(bloque);
    return true;
}

bool crear_archivo_en_files(uint32_t query_id, const char *fileName, const char *tagName)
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

    if (!crear_directorio_recursivo(filepath))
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
static bool copy_file_contents(const char *src, const char *dst)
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
static bool find_physical_for_logical(const char *logical_path, char *out_physical, size_t out_len)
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
static bool find_free_physical_index(int *out_index)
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

// --- Helpers para manipular BLOCKS en metadata ---
// Establece el valor del bloque físico en la posición logical_idx dentro de BLOCKS del metadata del file:tag
static bool establecer_block_en_metadata(const char *fileName, const char *tagName, int logical_idx, int phys_idx)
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

// Verifica si el bloque físico (por índice) NO tiene referencias lógicas
// y libera su bit en el bitmap en ese caso. Usa stat sobre el archivo físico
static void liberar_bitmap_si_no_hay_referencias(int phys_idx)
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

// TODO: Que al asignarle un bloque fisico nuevo al file:tag, lo agregue en blocks del metadata.config dentro del file:tag y que desasigne el que fue desasignado. metadata.config. Campo BLOCKS=[x,y,z...]. x, y, z son enteros. Revisar que tipo

// Escribe contenido en file:tag manejando COW si es necesario
bool escribir_file_tag(int query_id, const char* fileName, const char* tagName, size_t direccionBase, const char* contenido, size_t contenido_len)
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

    // 2) obtener primer bloque y offset
    FILE *f = NULL;
    int offset_interno = 0;
    int rc = buscar_bloque_por_direccion(fileName, tagName, direccionBase, NULL, &f, &offset_interno);
    if (rc != 0)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: buscar_bloque_por_direccion fallo (%d)", query_id, rc);
        return false;
    }

    // 3) validar espacio restante total
    int restante = espacio_restante_desde_bloque(f, offset_interno);
    if (restante < 0)
    {
        fclose(f);
        log_error(storage_logger, "##%d - escribir_file_tag: error calculando espacio restante (rc=%d)", query_id, restante);
        return false;
    }

    if ((size_t)restante < contenido_len)
    {
        // obtener numero de bloques actuales desde metadata para logging
        char path_meta[PATH_MAX];
        snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);
        t_config *meta = config_create(path_meta);
        int bloques_count = -1;
        if (meta)
        {
            char **blocks = config_get_array_value(meta, "BLOCKS");
            if (blocks)
            {
                int i = 0;
                while (blocks[i] != NULL) { bloques_count++; i++; }
            }
            config_destroy(meta);
        }

        // calcular bloque inicial
        int bloque_inicial = (int)(direccionBase / BLOCK_SIZE);
        log_error(storage_logger, "##%d - escribir_file_tag: espacio insuficiente: contenido=%zu bytes, restante=%d bytes, bloques_totales=%d, bloque_inicio=%d, offset=%d", query_id, contenido_len, restante, bloques_count, bloque_inicial, offset_interno);
        fclose(f);
        return false;
    }

    // 4) escribir iterando por bloques lógicos
    size_t toWrite = contenido_len;
    size_t written = 0;
    size_t curDireccion = direccionBase;

    while (toWrite > 0)
    {
        FILE *blk = NULL;
        int blkOffset = 0;
        rc = buscar_bloque_por_direccion(fileName, tagName, curDireccion, NULL, &blk, &blkOffset);
        if (rc != 0)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: buscar_bloque_por_direccion (iter) fallo (%d)", query_id, rc);
            if (blk) fclose(blk);
            return false;
        }

        // calcular cuanto escribimos en este bloque
        int espacio_en_bloque = BLOCK_SIZE - blkOffset;
        size_t writeSize = toWrite;
        if (writeSize > (size_t)espacio_en_bloque)
            writeSize = (size_t)espacio_en_bloque;

        // resolver path logico del FILE*
        int fd = fileno(blk);
        char proc_path[64];
        snprintf(proc_path, sizeof(proc_path), "/proc/self/fd/%d", fd);
        char logical_path[PATH_MAX];
        ssize_t r = readlink(proc_path, logical_path, sizeof(logical_path) - 1);
        if (r == -1)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: no pude resolver path logico fd %d: %s", query_id, fd, strerror(errno));
            fclose(blk);
            return false;
        }
        logical_path[r] = '\0';

        struct stat st_log;
        if (stat(logical_path, &st_log) != 0)
        {
            log_error(storage_logger, "##%d - escribir_file_tag: stat sobre %s fallo: %s", query_id, logical_path, strerror(errno));
            fclose(blk);
            return false;
        }

    // detectar si hay otros enlaces duros
    // st_nlink cuenta todos los enlaces duros al inodo, incluyendo el archivo
    // en physical_blocks. Por convención hay 1 enlace en physical_blocks + N
    // enlaces en logical_blocks. Si N == 1 (st_nlink == 2) significa que
    // sólo un bloque lógico referencia este físico y se puede escribir
    // directamente. Si hay más de 1 bloque lógico (st_nlink > 2) entonces
    // debemos hacer COW.
    bool needs_cow = (st_log.st_nlink > 2);
    log_debug(storage_logger, "##%d - escribir_file_tag: st_nlink=%ld -> needs_cow=%s for %s", query_id, (long)st_log.st_nlink, needs_cow ? "YES" : "NO", logical_path);

        if (needs_cow)
        {
            // buscar archivo fisico origen
            char phys_src[PATH_MAX];
            if (!find_physical_for_logical(logical_path, phys_src, sizeof(phys_src)))
            {
                log_error(storage_logger, "##%d - escribir_file_tag: no encontre fisico para %s", query_id, logical_path);
                fclose(blk);
                return false;
            }

            // elegir nuevo indice fisico libre
            int new_idx;
            if (!find_free_physical_index(&new_idx))
            {
                log_error(storage_logger, "##%d - escribir_file_tag: no hay bloques fisicos libres para COW", query_id);
                fclose(blk);
                return false;
            }
            char phys_dst[PATH_MAX];
            snprintf(phys_dst, sizeof(phys_dst), "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, new_idx);

            // copiar contenido completo del fisico origen al nuevo fisico
            if (!copy_file_contents(phys_src, phys_dst))
            {
                log_error(storage_logger, "##%d - escribir_file_tag: fallo copiando %s -> %s", query_id, phys_src, phys_dst);
                fclose(blk);
                return false;
            }

            // escribir en el nuevo archivo fisico en la posicion blkOffset
            int outfd = open(phys_dst, O_WRONLY);
            if (outfd < 0)
            {
                log_error(storage_logger, "##%d - escribir_file_tag: no pude abrir %s para escribir: %s", query_id, phys_dst, strerror(errno));
                fclose(blk);
                return false;
            }
            if (lseek(outfd, blkOffset, SEEK_SET) == (off_t)-1)
            {
                log_error(storage_logger, "##%d - escribir_file_tag: lseek fallo en %s: %s", query_id, phys_dst, strerror(errno));
                close(outfd);
                fclose(blk);
                return false;
            }
            ssize_t w = write(outfd, contenido + written, writeSize);
            if (w != (ssize_t)writeSize)
            {
                log_error(storage_logger, "##%d - escribir_file_tag: error escribiendo %zd bytes en %s: %s", query_id, (ssize_t)writeSize, phys_dst, strerror(errno));
                close(outfd);
                fclose(blk);
                return false;
            }
            close(outfd);

            // reemplazar el hardlink logico para que apunte al nuevo fisico
            // cerramos el FILE* antes de manipular enlaces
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
                int logical_idx = -1;
                char *pfn = strrchr(logical_path, '/');
                if (pfn) pfn++;
                if (pfn)
                {
                    if (sscanf(pfn, "%6d.dat", &logical_idx) != 1)
                        sscanf(pfn, "%d", &logical_idx);
                }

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

            log_info(storage_logger, "##%d - escribir_file_tag: COW realizado %s -> %s (offset=%d len=%zu)", query_id, phys_src, phys_dst, blkOffset, writeSize);
        }
        else
        {
            // escribir directamente en el archivo abierto (no hay otros enlaces)
            if (fseek(blk, blkOffset, SEEK_SET) != 0)
            {
                log_error(storage_logger, "##%d - escribir_file_tag: fseek fallo en %s: %s", query_id, logical_path, strerror(errno));
                fclose(blk);
                return false;
            }
            size_t w = fwrite(contenido + written, 1, writeSize, blk);
            if (w != writeSize)
            {
                log_error(storage_logger, "##%d - escribir_file_tag: fwrite error en %s: %s", query_id, logical_path, strerror(errno));
                fclose(blk);
                return false;
            }
            fflush(blk);
            fclose(blk);
        }

        // avanzar
        toWrite -= writeSize;
        written += writeSize;
        curDireccion += writeSize;
    }

    log_info(storage_logger, "##%d - escribir_file_tag: escrito %zu bytes en %s:%s a partir de %zu", query_id, written, fileName, tagName, direccionBase);
    return true;
}

// FUNCION TRUNCAR

bool truncar_file_tag(uint32_t query_id, const char *fileName, const char *tagName, int nuevo_tamanio)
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
    if (mkdir(path_logical, 0777) == -1 && errno != EEXIST) // cambiar por crear directorio recursivo(?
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

            if (link(path_fisico, path_logico) == -1)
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
            snprintf(path_logico, sizeof(path_logico),
                     "%s/files/%s/%s/logical_blocks/%06d.dat",
                     PUNTO_MONTAJE, fileName, tagName, i);

            // eliminamos hardlink del logico
            if (unlink(path_logico) == -1)
            {
                log_error(storage_logger, "##%d - Error eliminando bloque lógico %06d: %s",
                          query_id, i, strerror(errno));
            }
            else
            {
                log_info(storage_logger, "##%d - Bloque lógico %06d eliminado.", query_id, i);
            }

            // Obtener el numero de bloque fisico
            int nro_bloque_fisico = atoi(bloques_actuales[i]);

            liberar_bloque_fisico(nro_bloque_fisico);
            log_info(storage_logger, "##%d - Hard Link Eliminado %s:%s - Lógico: %06d - Físico: %d", query_id, fileName, tagName, i, nro_bloque_fisico);
        }
    }

    // actualizar el metadata
    char tamanio_str[32];
    sprintf(tamanio_str, "%d", nuevo_tamanio);
    config_set_value(meta, "TAMANIO", tamanio_str);

    // FIX: armar la cadena BLOCKS=[...] correctamente
    // Usamos 4096 para estar seguros, podés ajustarlo.
    char new_blocks_str[4096] = "[";
    int pos = 1; // Empezar después del '['

    // 1. Copiar los bloques que ya existían
    // (Si achicamos, 'bloques_necesarios' es menor y este loop copia menos)
    for (int i = 0; i < bloques_actuales_count && i < bloques_necesarios; i++)
    {
        pos += sprintf(new_blocks_str + pos, "%s", bloques_actuales[i]);
        if (i < bloques_necesarios - 1) // Agregar coma si no es el último
            pos += sprintf(new_blocks_str + pos, ",");
    }

    // 2. Agregar los nuevos bloques '0' (si agrandamos)
    // (Si achicamos, este loop no se ejecuta)
    for (int i = bloques_actuales_count; i < bloques_necesarios; i++)
    {
        pos += sprintf(new_blocks_str + pos, "0");
        if (i < bloques_necesarios - 1) // Agregar coma si no es el último
            pos += sprintf(new_blocks_str + pos, ",");
    }

    pos += sprintf(new_blocks_str + pos, "]");

    config_set_value(meta, "BLOCKS", new_blocks_str);

    config_save(meta);
    config_destroy(meta);

    // Liberar la memoria del array que leímos
    if (bloques_actuales != NULL)
    {
        char **temp = bloques_actuales;
        while (*temp)
        {
            free(*temp);
            temp++;
        }
        free(bloques_actuales);
    }

    log_info(storage_logger, "##%d - File Truncado %s:%s - Tamaño: %d", query_id, fileName, tagName, nuevo_tamanio);
    return true;
}

bool tag_file(uint32_t query_id, const char *fileName, const char *tagOrigen, const char *tagDestino)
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

    if (mkdir(path_logical_destino, 0777) == -1) // usar crear direc recur(?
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

// funcion para calcular hash
char *calcular_hash_bloque(const char *path_bloque)
{
    log_info(storage_logger, "log hash1");
    FILE *archivo = fopen(path_bloque, "rb");
    if (!archivo)
    {
        log_error(storage_logger, "No se pudo abrir el bloque para calcular hash: %s", path_bloque);
        return NULL;
    }

    // determinamos el tamaño del archivo
    fseek(archivo, 0, SEEK_END);
    long tamanio = ftell(archivo);
    rewind(archivo);

    // leemos el contenido completo
    void *buffer = malloc(tamanio);
    fread(buffer, 1, tamanio, archivo);
    fclose(archivo);

    // calcular hash
    char *hash = crypto_md5(buffer, tamanio);

    free(buffer);
    return hash; // luego hay que liberarlo
}

bool commit_tag(uint32_t query_id, const char *fileName, const char *tagName)
{
    char path_tag[PATH_MAX];
    snprintf(path_tag, sizeof(path_tag), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagName);

    // verificamos que exista el tag
    if (access(path_tag, F_OK) != 0)
    {
        log_error(storage_logger, "El tag de origen no existe: %s", path_tag);
        return false;
    }

    // extraemos y verificamos el estado en metadata
    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);

    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "No se pudo abrir el metadata: %s", path_meta);
        return false;
    }

    char *estado_tag = config_get_string_value(meta, "ESTADO");

    // verificar que exista el estado
    if (!estado_tag)
    {
        log_error(storage_logger, "Metadata del tag %s no contiene el campo ESTADO", tagName);
        config_destroy(meta);
        return false;
    }

    // verificamos el estado
    if (strcmp(estado_tag, "COMMITED") == 0)
    {
        log_info(storage_logger, "El tag %s ya estaba en estado COMMITED", tagName);
        config_destroy(meta);
        return true;
    }

    // verificar que existan bloques logicos
    char **logical_blocks = config_get_array_value(meta, "BLOCKS");
    if (!logical_blocks)
    {
        log_error(storage_logger, "Metadata del tag %s no contiene el campo BLOCKS", tagName);
        config_destroy(meta);
        return false;
    }

    t_list *lista_hashes = list_create();

    // meto los hashes de los bloques a una lista

    for (int i = 0; logical_blocks[i] != NULL; i++)
    {
        char path_logico[PATH_MAX];
        snprintf(path_logico, sizeof(path_logico),
                 "%s/files/%s/%s/logical_blocks/%06d.dat",
                 PUNTO_MONTAJE, fileName, tagName, i);

        char *hash_tmp = calcular_hash_bloque(path_logico);
        if (!hash_tmp)
        {
            log_error(storage_logger, "Hash nulo o error al leer bloque lógico %d (%s)", i, path_logico);
            continue;
        }

        // Duplicamos porque crypto_md5 devuelve un buffer estático
        char *hash_bloque = strdup(hash_tmp);
        list_add(lista_hashes, hash_bloque);

        log_info(storage_logger, "Hash bloque %d: %s", i, hash_bloque);
    }

    // creo config del hash index
    char path_hash_index[PATH_MAX];
    snprintf(path_hash_index, sizeof(path_hash_index),
             "%s/blocks_hash_index.config", PUNTO_MONTAJE);

    t_config *hash_index = config_create(path_hash_index);

    if (!hash_index)
    {
        log_error(storage_logger, "Error: config_create devolvió NULL para %s", path_hash_index);
        list_destroy_and_destroy_elements(lista_hashes, free);
        config_destroy(meta);
        return false;
    }

    // cantidad de bloques logicos
    int bloques[1024];
    int cant_bloques = 0;
    for (int k = 0; logical_blocks[k] != NULL; k++)
    {
        bloques[k] = atoi(logical_blocks[k]);
        cant_bloques++;
    }

    for (int i = 0; i < list_size(lista_hashes); i++)
    {

        char *hash_actual = list_get(lista_hashes, i);
        if (config_has_property(hash_index, hash_actual))
        {

            int num_bloque_fisico = config_get_int_value(hash_index, hash_actual);
            int num_bloque_actual = atoi(logical_blocks[i]);
            if (num_bloque_fisico != num_bloque_actual)
            {
                // Paths
                char path_logico[PATH_MAX];
                snprintf(path_logico, sizeof(path_logico),
                         "%s/files/%s/%s/logical_blocks/%06d.dat",
                         PUNTO_MONTAJE, fileName, tagName, i);

                char path_fisico_existente[PATH_MAX];
                snprintf(path_fisico_existente, sizeof(path_fisico_existente),
                         "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, num_bloque_fisico);

                char path_fisico_actual[PATH_MAX];
                snprintf(path_fisico_actual, sizeof(path_fisico_actual),
                         "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, num_bloque_actual);

                // Reapuntar el lógico al físico existente
                if (unlink(path_logico) == -1)
                    log_error(storage_logger, "Error eliminando hardlink lógico %d: %s", i, strerror(errno));

                // Liberar bloque fisico actual
                liberar_bloque_fisico(num_bloque_actual);

                if (link(path_fisico_existente, path_logico) == -1)
                    log_error(storage_logger, "Error linkeando lógico %d → físico %d: %s", i, num_bloque_fisico, strerror(errno));
                else
                    log_info(storage_logger, "Bloque lógico %d ahora apunta al físico %d", i, num_bloque_fisico);

                // Convertimos logical_blocks[] a enteros
                // Actualizamos el bloque correspondiente
                bloques[i] = num_bloque_fisico;

                // Reconstruims el string para luego guardarlo en config de metadata
                char blocks_str[512];
                int pos = 0;
                pos += snprintf(blocks_str + pos, sizeof(blocks_str) - pos, "[");
                for (int k = 0; k < cant_bloques; k++)
                {
                    pos += snprintf(blocks_str + pos, sizeof(blocks_str) - pos, "%04d", bloques[k]);
                    if (k < cant_bloques - 1)
                        pos += snprintf(blocks_str + pos, sizeof(blocks_str) - pos, ",");
                }
                pos += snprintf(blocks_str + pos, sizeof(blocks_str) - pos, "]");

                // Guardamos en metadata y persistir
                config_set_value(meta, "BLOCKS", blocks_str);
                config_save(meta);

                log_info(storage_logger, "Metadata actualizado: %s", blocks_str);
            }
        }
        else
        {
            // agregamos hash en el índice
            int num_bloque_actual = atoi(logical_blocks[i]);
            char valor_str[16];
            sprintf(valor_str, "%d", num_bloque_actual);

            config_set_value(hash_index, hash_actual, valor_str);
            

            log_info(storage_logger, "Hash nuevo agregado al indice: %s = %d", hash_actual, num_bloque_actual);
        }
    }

    config_save(hash_index);

    config_set_value(meta, "ESTADO", "COMMITED");
    config_save(meta);
    log_info(storage_logger, "##%d - Commit de File:Tag %s:%s", query_id, fileName, tagName);

    list_destroy_and_destroy_elements(lista_hashes, free); // liberamos
    config_destroy(meta);
    config_destroy(hash_index);
    return true;
}