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