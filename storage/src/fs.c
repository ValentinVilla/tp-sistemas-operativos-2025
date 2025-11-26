#include "fs.h"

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
bool modificar_archivo_fisico(int blockNumber, const char *data, size_t dataSize, size_t byteStart, size_t length)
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

// Lee un bloque lógico completo y lo copia en out_buf (debe tener al menos BLOCK_SIZE bytes)
bool leer_file_tag(int query_id, const char *fileName, const char *tagName, int logical_idx, char *out_buf, size_t buf_len, char **out_error_msg)
{
    if (!fileName || !tagName || !out_buf)
    {
        log_error(storage_logger, "##%d - leer_file_tag: argumentos invalidos", query_id);
        if (out_error_msg)
            *out_error_msg = strdup("Argumentos inválidos en leer_file_tag");
        return false;
    }
    if (logical_idx < 0)
    {
        log_error(storage_logger, "##%d - leer_file_tag: logical_idx invalido %d", query_id, logical_idx);
        if (out_error_msg)
        {
            char temp[256];
            snprintf(temp, sizeof(temp), "Índice de bloque lógico inválido: %d", logical_idx);
            *out_error_msg = strdup(temp);
        }
        return false;
    }
    if (buf_len < (size_t)BLOCK_SIZE)
    {
        log_error(storage_logger, "##%d - leer_file_tag: buffer insuficiente (buf_len=%zu, BLOCK_SIZE=%d)", query_id, buf_len, BLOCK_SIZE);
        if (out_error_msg)
            *out_error_msg = strdup("Buffer insuficiente para lectura");
        return false;
    }

    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);
    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "##%d - leer_file_tag: no se pudo abrir metadata %s", query_id, path_meta);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "No se pudo abrir metadata de %s:%s", fileName, tagName);
            *out_error_msg = strdup(temp);
        }
        return false;
    }

    char *tamanio_str = config_get_string_value(meta, "TAMANIO");

    if (!tamanio_str)
    {
        log_error(storage_logger, "##%d - leer_file_tag: TAMANIO ausente en metadata %s", query_id, path_meta);
        if (out_error_msg)
            *out_error_msg = strdup("Metadata de archivo incompleta (TAMANIO ausente)");
        config_destroy(meta);
        return false;
    }

    int tamanio_bytes = atoi(tamanio_str);
    int max_bloques_validos = (int)ceil((double)tamanio_bytes / (double)BLOCK_SIZE);

    if (logical_idx >= max_bloques_validos)
    {
        // Esto captura el error "Lectura o escritura fuera de limite"
        log_error(storage_logger, "##%d - leer_file_tag: Lectura o escritura fuera de limite. Bloque %d >= Max bloques %d",
                  query_id, logical_idx, max_bloques_validos);
        if (out_error_msg)
        {
            char temp[256];
            snprintf(temp, sizeof(temp), "Lectura o escritura fuera de limite. Bloque %d (Max: %d)", logical_idx, max_bloques_validos - 1);
            *out_error_msg = strdup(temp);
        }
        config_destroy(meta);
        return false;
    }
    
    /*
    // El check del límite ya pasó. Ahora verificamos si el array BLOCKS llega hasta este punto.
    char **blocks = config_get_array_value(meta, "BLOCKS");
    if (!blocks)
    {
        log_error(storage_logger, "##%d - leer_file_tag: BLOCKS ausente en metadata %s", query_id, path_meta);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "BLOCKS ausente en metadata de %s:%s", fileName, tagName);
            *out_error_msg = strdup(temp);
        }
        config_destroy(meta);
        return false;
    }

    int blocks_count = 0;
    while (blocks[blocks_count] != NULL)
        blocks_count++;

    if (logical_idx >= blocks_count)
    {
        log_error(storage_logger, "##%d - leer_file_tag: logical_idx fuera de rango en BLOCKS array %d >= %d", query_id, logical_idx, blocks_count);
        if (out_error_msg)
        {
            char temp[256];
            snprintf(temp, sizeof(temp), "Bloque %d es válido por TAMANIO, pero no está asignado en la lista BLOCKS.", logical_idx);
            *out_error_msg = strdup(temp);
        }
        config_destroy(meta);
        return false;
    }
    */

    // Aquí usamos blocks[logical_idx] para construir la ruta al hard link
    char logical_path[PATH_MAX];
    snprintf(logical_path, sizeof(logical_path), "%s/files/%s/%s/logical_blocks/%06d.dat", PUNTO_MONTAJE, fileName, tagName, logical_idx);

    FILE *f = fopen(logical_path, "rb");
    if (!f)
    {
        log_error(storage_logger, "##%d - leer_file_tag: no se pudo abrir %s: %s", query_id, logical_path, strerror(errno));
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "No se pudo abrir bloque lógico %d: %s", logical_idx, strerror(errno));
            *out_error_msg = strdup(temp);
        }
        config_destroy(meta);
        return false;
    }

    size_t readed = fread(out_buf, 1, BLOCK_SIZE, f);
    if (readed != (size_t)BLOCK_SIZE)
    {
        if (feof(f))
            log_warning(storage_logger, "##%d - leer_file_tag: EOF inesperado leyendo %s (leidos=%zu)", query_id, logical_path, readed);
        else
            log_error(storage_logger, "##%d - leer_file_tag: error fread en %s: %s", query_id, logical_path, strerror(errno));

        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Error al leer bloque: solo se leyeron %zu de %d bytes", readed, BLOCK_SIZE);
            *out_error_msg = strdup(temp);
        }
        fclose(f);
        config_destroy(meta);
        return false;
    }

    fclose(f);
    config_destroy(meta);
    return true;
}

bool crear_archivo_en_files(uint32_t query_id, const char *fileName, const char *tagName, char **out_error_msg)
{
    if (!fileName || !tagName)
    {
        log_error(storage_logger, "##%d - Error: fileName o tagName es NULL", query_id);
        if (out_error_msg)
            *out_error_msg = strdup("fileName o tagName es NULL");
        return false;
    }

    // Validar si el File:Tag ya existe
    char path_tag[PATH_MAX];
    snprintf(path_tag, sizeof(path_tag), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagName);

    if (access(path_tag, F_OK) == 0)
    {
        log_error(storage_logger, "##%d - Error: File:Tag %s:%s ya existe", query_id, fileName, tagName);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "File:Tag %s:%s ya existe", fileName, tagName);
            *out_error_msg = strdup(temp);
        }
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
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Error creando directorio %s", dirbase);
            *out_error_msg = strdup(temp);
        }
        return false;
    }

    // PUNTO_MONTAJE/files/<fileName>/<tagName>
    snprintf(dirdoc, sizeof(dirdoc), "%s/%s", dirbase, tagName);
    if (!crear_directorio_recursivo(dirdoc))
    {
        log_error(storage_logger, "##%d - Error creando directorio %s", query_id, dirdoc);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Error creando directorio %s", dirdoc);
            *out_error_msg = strdup(temp);
        }
        return false;
    }

    // PUNTO_MONTAJE/files/<fileName>/<tagName>/logical_blocks
    snprintf(filepath, sizeof(filepath), "%s/logical_blocks", dirdoc);

    if (!crear_directorio_recursivo(filepath))
    {
        log_error(storage_logger, "##%d - Error creando el directorio logical_blocks: %s", query_id, filepath);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Error creando directorio logical_blocks: %s", filepath);
            *out_error_msg = strdup(temp);
        }
        return false;
    }

    // creacion de metadata
    char meta_path[PATH_MAX];
    snprintf(meta_path, sizeof(meta_path), "%s/metadata.config", dirdoc);

    FILE *meta = fopen(meta_path, "w");
    if (!meta)
    {
        log_error(storage_logger, "##%d - Error creando metadata: %s", query_id, meta_path);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Error creando metadata: %s", meta_path);
            *out_error_msg = strdup(temp);
        }
        return false;
    }
    fprintf(meta, "TAMANIO=0\n");
    fprintf(meta, "BLOCKS=[]\n");
    fprintf(meta, "ESTADO=WORK_IN_PROGRESS\n");
    fclose(meta);

    log_info(storage_logger, "##%d - File Creado %s:%s", query_id, fileName, tagName);

    return true;
}

// FUNCION TRUNCAR
bool truncar_file_tag(uint32_t query_id, const char *fileName, const char *tagName, int nuevo_tamanio, char **out_error_msg)
{

    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);

    if (estado_tag_es(fileName, tagName, "COMMITED"))
    {
        log_error(storage_logger, "##%d - truncar_file_tag: intento de truncar en %s:%s con ESTADO=COMMITED", query_id, fileName, tagName);

        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "No se pudo truncar %s:%s porque esta en COMMITED", fileName, tagName);
            *out_error_msg = strdup(temp);
        }

        return false;
    }

    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "No se pudo abrir el metadata: %s", path_meta);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "No se pudo abrir metadata de %s:%s", fileName, tagName);
            *out_error_msg = strdup(temp);
        }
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

    char tamanio_str[32];
    sprintf(tamanio_str, "%d", nuevo_tamanio);
    config_set_value(meta, "TAMANIO", tamanio_str); 

    // FIX: armar la cadena BLOCKS=[...] correctamente
    char new_blocks_str[4096] = "["; 
    int pos = 1;

    for (int i = 0; i < bloques_necesarios; i++)
    {
        if (i < bloques_actuales_count)
        {
            // Bloque existente: preservamos el número de bloque físico
            pos += sprintf(new_blocks_str + pos, "%s", bloques_actuales[i]);
        }
        else
        {
            // Bloque nuevo (agrandar): lo marcamos como no asignado ("0")
            pos += sprintf(new_blocks_str + pos, "0");
        }

        if (i < bloques_necesarios - 1) // Agrega coma si no es el último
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

bool tag_file(uint32_t query_id, const char *fileName, const char *tagOrigen, const char *tagDestino, char **out_error_msg)
{

    // verifico que exista el path del tag origen
    char path_origen[PATH_MAX];
    snprintf(path_origen, sizeof(path_origen), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagOrigen);

    if (access(path_origen, F_OK) != 0)
    {
        log_error(storage_logger, "El tag de origen no existe: %s", path_origen);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Tag de origen %s:%s no existe", fileName, tagOrigen);
            *out_error_msg = strdup(temp);
        }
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
            if (out_error_msg)
            {
                char temp[512];
                snprintf(temp, sizeof(temp), "Tag destino %s:%s ya existe", fileName, tagDestino);
                *out_error_msg = strdup(temp);
            }
            return false;
        }
        else
        {
            log_error(storage_logger, "Error creando el directorio destino: %s", strerror(errno));
            if (out_error_msg)
            {
                char temp[512];
                snprintf(temp, sizeof(temp), "Error creando directorio destino: %s", strerror(errno));
                *out_error_msg = strdup(temp);
            }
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

bool commit_tag(uint32_t query_id, const char *fileName, const char *tagName, char **out_error_msg)
{
    char path_tag[PATH_MAX];
    snprintf(path_tag, sizeof(path_tag), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagName);

    // verificamos que exista el tag
    if (access(path_tag, F_OK) != 0)
    {
        log_error(storage_logger, "El tag de origen no existe: %s", path_tag);
        if (out_error_msg)
        {
            char temp[512];
            snprintf(temp, sizeof(temp), "Tag %s:%s no existe", fileName, tagName);
            *out_error_msg = strdup(temp);
        }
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

        // log_info(storage_logger, "Hash bloque %d: %s", i, hash_bloque);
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

                //log_info(storage_logger, "Metadata actualizado: %s", blocks_str);
            }
        }
        else
        {
            
            int num_bloque_actual = atoi(logical_blocks[i]);
            char valor_str[16];
            sprintf(valor_str, "%d", num_bloque_actual);

            config_set_value(hash_index, hash_actual, valor_str);

            //log_info(storage_logger, "Hash nuevo agregado al indice: %s = %d", hash_actual, num_bloque_actual);
        }
    }

    config_save(hash_index);

    config_set_value(meta, "ESTADO", "COMMITED");
    config_save(meta);
    if(query_id == 8989){      // Esto es para que el commit del initial base no loguee la query id pues no hay
        log_info(storage_logger, "Commit de File:Tag %s:%s", fileName, tagName);
    }
    else{
    log_info(storage_logger, "##%d - Commit de File:Tag %s:%s", query_id, fileName, tagName);
    }

    list_destroy_and_destroy_elements(lista_hashes, free); // liberamos
    config_destroy(meta);
    config_destroy(hash_index);
    return true;
}

// HELPERS ESCRIBIR FILE TAG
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
bool buscar_indice_fisico_libre(int *out_index)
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

// Establece el valor del bloque físico en la posición logical_idx dentro de BLOCKS del metadata del file:tag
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
        while (blocks[blocks_count] != NULL)
            blocks_count++;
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
void liberar_bitmap_si_no_hay_referencias(int phys_idx)
{
    if (phys_idx <= 0) // ← También saltar bloque 0
        return;

    char phys_path[PATH_MAX];
    snprintf(phys_path, sizeof(phys_path), "%s/physical_blocks/block%04d.dat",
             PUNTO_MONTAJE, phys_idx);

    struct stat st;
    if (stat(phys_path, &st) != 0)
    {
        log_warning(storage_logger, "liberar_bitmap_si_no_hay_referencias: stat falló para %s: %s",
                    phys_path, strerror(errno));
        return;
    }

    // LOG PARA DEBUG
    log_info(storage_logger, "Bloque físico %d tiene %ld hardlinks", phys_idx, (long)st.st_nlink);

    // CORREGIR: Si solo queda el archivo físico (st_nlink == 1), liberar
    if (st.st_nlink == 1)
    {
        // Solo queda el bloque físico, sin referencias lógicas
        pthread_mutex_lock(&g_bitmap_mutex);

        // Re-stat para confirmar (doble check)
        if (stat(phys_path, &st) == 0 && st.st_nlink == 1)
        {
            if (phys_idx >= 0 && phys_idx < (FS_SIZE / BLOCK_SIZE))
            {
                bitarray_clean_bit(g_bitmap, phys_idx);

                if (g_bitmap_mem && g_tamanio_bitmap > 0)
                    msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC);

                log_info(storage_logger, "Bloque físico %d LIBERADO del bitmap", phys_idx);
            }
        }

        pthread_mutex_unlock(&g_bitmap_mutex);
    }
    else
    {
        // Aún hay hardlinks lógicos (otros File:Tag lo usan)
        log_info(storage_logger, "Bloque físico %d NO se libera (%ld referencias restantes)",
                 phys_idx, (long)(st.st_nlink - 1));
    }
}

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

    config_destroy(meta);
    return igual;
}

// ESCRIBIR
bool escribir_file_tag(int query_id, const char *fileName, const char *tagName, int logical_block_index, const char *contenido, char **out_error_msg)
{
    char path_tag[PATH_MAX];
    snprintf(path_tag, sizeof(path_tag), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagName);

    if (access(path_tag, F_OK) != 0)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: File:Tag %s:%s no existe",
                  query_id, fileName, tagName);
        if (out_error_msg)
            *out_error_msg = strdup("File:Tag no existe");
        return false;
    }

    if (logical_block_index < 0)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: logical_block_index invalido %d",
                  query_id, logical_block_index);
        if (out_error_msg)
            *out_error_msg = strdup("Índice de bloque inválido (negativo)");
        return false;
    }

    // 1) validar estado
    if (estado_tag_es(fileName, tagName, "COMMITED"))
    {
        log_error(storage_logger, "##%d - escribir_file_tag: intento de escribir en %s:%s con ESTADO=COMMITED", query_id, fileName, tagName);
        if (out_error_msg)
            *out_error_msg = strdup("Se intento WRITE en un archivo COMMITED");
        return false;
    }

    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config",
             PUNTO_MONTAJE, fileName, tagName);

    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: no se pudo leer metadata de %s:%s",
                  query_id, fileName, tagName);
        if (out_error_msg)
            *out_error_msg = strdup("Error leyendo metadata");
        return false;
    }

    int tamanio = config_get_int_value(meta, "TAMANIO");
    int bloques_totales = (int)ceil((double)tamanio / (double)BLOCK_SIZE);
    config_destroy(meta);

    // Validar que el bloque esté dentro del rango
    if (logical_block_index >= bloques_totales)
    {
        log_error(storage_logger, "##%d - escribir_file_tag: intento de escribir fuera de límite. "
                                  "Bloque %d >= tamaño %d bloques (%d bytes)",
                  query_id, logical_block_index, bloques_totales, tamanio);
        if (out_error_msg)
        {
            char temp[256];
            snprintf(temp, sizeof(temp),
                     "Escritura fuera de límite: bloque %d >= %d bloques",
                     logical_block_index, bloques_totales);
            *out_error_msg = strdup(temp);
        }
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
        if (pp_tmp)
            pp_tmp++;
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
            if (pp)
                pp++;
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

// Elimina el hardlink lógico correspondiente a logical_idx dentro de file:tag.
// Actualiza el campo BLOCKS en metadata (pone "0" en la posición) y
// llama a chequear_y_liberar_fisico() para liberar el físico si no está referenciado.
bool eliminar_bloque_logico(uint32_t query_id, const char *fileName, const char *tagName, int logical_idx)
{
    if (!fileName || !tagName)
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: argumentos invalidos", query_id);
        return false;
    }

    if (logical_idx < 0)
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: logical_idx invalido %d", query_id, logical_idx);
        return false;
    }

    // No permitir eliminar si el tag está commited
    if (estado_tag_es(fileName, tagName, "COMMITED"))
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: intento de eliminar en %s:%s con ESTADO=COMMITED", query_id, fileName, tagName);
        return false;
    }

    // Abrir metadata
    char path_meta[PATH_MAX];
    snprintf(path_meta, sizeof(path_meta), "%s/files/%s/%s/metadata.config", PUNTO_MONTAJE, fileName, tagName);
    t_config *meta = config_create(path_meta);
    if (!meta)
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: no se pudo abrir metadata %s", query_id, path_meta);
        return false;
    }

    char **blocks = config_get_array_value(meta, "BLOCKS");
    if (!blocks)
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: BLOCKS ausente en metadata %s", query_id, path_meta);
        config_destroy(meta);
        return false;
    }

    int blocks_count = 0;
    while (blocks[blocks_count] != NULL)
        blocks_count++;

    if (logical_idx >= blocks_count)
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: logical_idx fuera de rango %d >= %d", query_id, logical_idx, blocks_count);
        config_destroy(meta);
        return false;
    }

    // obtener indice fisico actual (si es "0" o no numerico, se considera inexistente)
    int phys_idx = 0;
    if (blocks[logical_idx] != NULL && strlen(blocks[logical_idx]) > 0)
        phys_idx = atoi(blocks[logical_idx]);

    // construir ruta al bloque lógico
    char logical_path[PATH_MAX];
    snprintf(logical_path, sizeof(logical_path), "%s/files/%s/%s/logical_blocks/%06d.dat", PUNTO_MONTAJE, fileName, tagName, logical_idx);

    // eliminar hardlink lógico
    if (access(logical_path, F_OK) == 0)
    {
        if (unlink(logical_path) != 0)
        {
            log_error(storage_logger, "##%d - eliminar_bloque_logico: error eliminando %s: %s", query_id, logical_path, strerror(errno));
            config_destroy(meta);
            return false;
        }
        log_info(storage_logger, "##%d - eliminar_bloque_logico: hardlink lógico eliminado %s", query_id, logical_path);
    }
    else
    {
        log_warning(storage_logger, "##%d - eliminar_bloque_logico: bloque lógico no existe %s", query_id, logical_path);
    }

    // actualizar BLOCKS en metadata poniendo "0" en la posicion
    int buf_sz = (blocks_count + 2) * 16;
    char *new_blocks = malloc(buf_sz);
    if (!new_blocks)
    {
        log_error(storage_logger, "##%d - eliminar_bloque_logico: malloc fallo", query_id);
        config_destroy(meta);
        return false;
    }
    int pos = 0;
    pos += snprintf(new_blocks + pos, buf_sz - pos, "[");
    for (int i = 0; i < blocks_count; i++)
    {
        if (i == logical_idx)
            pos += snprintf(new_blocks + pos, buf_sz - pos, "0");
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

    // Ahora chequear y liberar el bloque físico si ya no está referenciado
    if (phys_idx >= 0)
        liberar_bitmap_si_no_hay_referencias(phys_idx);

    return true;
}

bool eliminar_tag_completo(uint32_t query_id, const char *fileName, const char *tagName)
{
    if (!fileName || !tagName)
    {
        log_error(storage_logger, "##%d - eliminar_tag_completo: argumentos inválidos", query_id);
        return false;
    }

    // Construir path del tag
    char tag_path[PATH_MAX];
    snprintf(tag_path, sizeof(tag_path), "%s/files/%s/%s", PUNTO_MONTAJE, fileName, tagName);

    // Verificar que el tag existe
    if (access(tag_path, F_OK) != 0)
    {
        log_error(storage_logger, "##%d - eliminar_tag_completo: tag no existe %s:%s",
                  query_id, fileName, tagName);
        return false;
    }

    // ✅ PASO 1: Leer metadata ANTES de eliminar
    char metadata_path[PATH_MAX];
    snprintf(metadata_path, sizeof(metadata_path), "%s/metadata.config", tag_path);

    t_config *meta = config_create(metadata_path);
    if (!meta)
    {
        log_error(storage_logger, "##%d - No se pudo leer metadata", query_id);
        return false;
    }

    char **blocks = config_get_array_value(meta, "BLOCKS");
    if (!blocks)
    {
        log_error(storage_logger, "##%d - No se pudo leer BLOCKS del metadata", query_id);
        config_destroy(meta);
        return false;
    }

    // ✅ PASO 2: Copiar los índices físicos a un array temporal
    int blocks_count = 0;
    while (blocks[blocks_count] != NULL)
        blocks_count++;

    int *physical_blocks = malloc(blocks_count * sizeof(int));
    for (int i = 0; i < blocks_count; i++)
    {
        physical_blocks[i] = atoi(blocks[i]);
        log_info(storage_logger, "##%d - Bloque lógico %d → físico %d",
                 query_id, i, physical_blocks[i]);
    }

    config_destroy(meta);

    // ✅ PASO 3: AHORA SÍ, eliminar el directorio del tag (y sus hardlinks lógicos)
    char comando[PATH_MAX + 20];
    snprintf(comando, sizeof(comando), "rm -rf \"%s\"", tag_path);

    if (system(comando) != 0)
    {
        log_error(storage_logger, "##%d - Error al eliminar directorio del tag: %s",
                  query_id, tag_path);
        free(physical_blocks);
        return false;
    }

    log_info(storage_logger, "##%d - Directorio del tag eliminado: %s", query_id, tag_path);

    // ✅ PASO 4: Liberar bloques físicos del bitmap (ahora que los hardlinks lógicos ya no existen)
    for (int i = 0; i < blocks_count; i++)
    {
        int phys_idx = physical_blocks[i];
        if (phys_idx > 0)
        {
            liberar_bitmap_si_no_hay_referencias(phys_idx);
            log_info(storage_logger, "##%d - Procesado bloque físico %d", query_id, phys_idx);
        }
    }

    free(physical_blocks);

    log_info(storage_logger, "##%d - Tag eliminado completamente: %s:%s",
             query_id, fileName, tagName);

    return true;
}