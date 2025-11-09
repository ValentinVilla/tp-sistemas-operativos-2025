#include "fs_init.h"

void inicializar_filesystem(char* fresh_start) {
    if (strcmp(fresh_start, "TRUE") == 0) {
        log_info(storage_logger, "FRESH_START=TRUE - Limpiando y creando estructura inicial del File System.");

        limpiar_directorio(PUNTO_MONTAJE);
        crear_estructura_inicial();
        crear_initial_file();

        log_info(storage_logger, "File System inicializado correctamente.");
    } else {
        log_info(storage_logger, "FRESH_START=FALSE - Manteniendo contenido preexistente.");

        char* path_bitmap[512];
        snprintf(path_bitmap, sizeof(path_bitmap), "%s/bitmap.bin", PUNTO_MONTAJE);

        int cant_bloques = FS_SIZE / BLOCK_SIZE;

        if (!cargar_bitmap(path_bitmap, cant_bloques, storage_logger)) {
            log_error(storage_logger, "Error al cargar bitmap existente");
            exit(EXIT_FAILURE);
        }
    }
}

bool cargar_bitmap(char* path_bitmap, int cant_bloques, t_log* storage_logger){

    g_tamanio_bitmap = (cant_bloques + 7) / 8;

    g_bitmap_fd = open(path_bitmap, O_RDWR, S_IRUSR | S_IWUSR);
    if (g_bitmap_fd == -1) {
        log_error(storage_logger, "No se pudo abrir el archivo bitmap.bin existente");
        return false;
    }

    g_bitmap_mem = mmap(NULL, g_tamanio_bitmap, PROT_READ | PROT_WRITE, MAP_SHARED, g_bitmap_fd, 0);
    if (g_bitmap_mem == MAP_FAILED) {
        log_error(storage_logger, "Error en mmap del bitmap existente");
        close(g_bitmap_fd);
        return false;
    }
    
    g_bitmap = bitarray_create_with_mode(g_bitmap_mem, g_tamanio_bitmap, LSB_FIRST);

    if (!g_bitmap) {
        log_error(storage_logger, "Error al crear bitarray desde archivo existente");
        munmap(g_bitmap_mem, g_tamanio_bitmap);
        //close(g_bitmap_fd);
        return false;
    }

    log_info(storage_logger, "Bitmap existente cargado correctamente");
    return true;
}
void sincronizar_bitmap() {
    if (!g_bitmap_mem) {
        log_error(storage_logger, "No se puede sincronizar bitmap: memoria no mapeada");
        return;
    }

    if (msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC) == -1) {
        log_error(storage_logger, "Error sincronizando bitmap: %s", strerror(errno));
    }
}

void limpiar_directorio(const char* path) {
    DIR* dir = opendir(path);
    if (!dir){
        log_error(storage_logger, "No se pudo abrir el directorio %s para limpieza", path);
        exit(EXIT_FAILURE);
    }

    struct dirent* entry; // Estructura que representa una entrada en el directorio, osea imagina una carpeta bueno una entrada es un archivo o una carpeta dentro de esa carpeta (lease carpeta como directorio)
    char fullpath[512];   // esto despues es el path con el punto de montaje + el nombre del archivo o carpeta (lo construyo abajo)

    while ((entry = readdir(dir)) != NULL) {    // Se recorren todas las entradas del directorio con readdir
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) // Ignorar . y .. ya que sino se entra en un loop infinito debido a que estos apuntan al mismo directorio y al padre respectivamente   
            continue;

        snprintf(fullpath, sizeof(fullpath), "%s/%s", path, entry->d_name); // Construir path completo de la entrada

        if (strcmp(entry->d_name, "superblock.config") == 0)    // Chequea si es el superblock.config para no borrarlo, ya que este no se borra nunca
            continue;

        struct stat st; // Estructura para obtener info del archivo
        stat(fullpath, &st);    // Stat lo que nos dice es el tipo de archivo (si es directorio o un archivo/file)

        if (S_ISDIR(st.st_mode)) {  // Si es un directorio, se llama recursivamente a limpiar_directorio, es decir esta funcion xd, y luego se elimina el directorio con rmdir
            limpiar_directorio(fullpath);
            rmdir(fullpath);
        } else {                    // Si es un archivo, se elimina con remove
            remove(fullpath);
        }
    }

    closedir(dir);
}


void crear_directorio_si_no_existe(const char* path) {
    struct stat st = {0};   // Estructura para obtener info del archivo/directorio
    if (stat(path, &st) == -1) { // Si no existe el directorio, se crea con mkdir
        mkdir(path, 0777);
    }
}

void crear_bitmap_y_mmapear(const char* path, int cant_bloques) {
    g_tamanio_bitmap = (cant_bloques + 7) / 8;

    g_bitmap_fd = open(path, O_RDWR | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (g_bitmap_fd == -1) {
        log_error(storage_logger, "No se pudo crear el archivo bitmap.bin");
        exit(EXIT_FAILURE);
    }

    // Aseguramos que el archivo tenga el tamanio correcto
    ftruncate(g_bitmap_fd, g_tamanio_bitmap);

    // Mapeamos el archivo en memoria y guardamos en variables globales
    g_bitmap_fd = open(path, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR);
    if (g_bitmap_fd == -1) {
        log_error(storage_logger, "No se pudo abrir/crear el archivo bitmap.bin");
        exit(EXIT_FAILURE);
    }

    // Aseguramos que el archivo tenga el tamanio correcto
    if (ftruncate(g_bitmap_fd, g_tamanio_bitmap) != 0) {
        log_error(storage_logger, "Error al truncar bitmap.bin");
        close(g_bitmap_fd);
        exit(EXIT_FAILURE);
    }

    g_bitmap_mem = mmap(NULL, g_tamanio_bitmap, PROT_READ | PROT_WRITE, MAP_SHARED, g_bitmap_fd, 0);
    if (g_bitmap_mem == MAP_FAILED) {
        log_error(storage_logger, "Error en mmap del bitmap");
        close(g_bitmap_fd);
        exit(EXIT_FAILURE);
    }

    // Creamos el bitarray de commons a partir del mmap
    g_bitmap = bitarray_create_with_mode(g_bitmap_mem, g_tamanio_bitmap, LSB_FIRST);

    if (!g_bitmap) {
        log_error(storage_logger, "Error al crear bitarray para bitmap");
        munmap(g_bitmap_mem, g_tamanio_bitmap);
        close(g_bitmap_fd);
        exit(EXIT_FAILURE);
    }

    // Inicializamos todos los bits en 0
    for (int i = 0; i < cant_bloques; i++) {
        bitarray_clean_bit(g_bitmap, i);
    }

    // Marcamos el bloque 0 como ocupado (ya que se usa para initial_file:BASE)
    bitarray_set_bit(g_bitmap, 0);

    // Inicializar mutex para proteger el bitmap
    pthread_mutex_init(&g_bitmap_mutex, NULL);

    // Sincronizamos cambios al archivo
    msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC);

    // No desmapeamos: mantenemos g_bitmap_mem mapeado mientras corre el proceso
    close(g_bitmap_fd);

    log_info(storage_logger, "Bitmap creado y bloque 0 reservado correctamente");
}

void crear_estructura_inicial() {
    char path_bitmap[512], path_hash[512], path_phys[512], path_files[512];
    snprintf(path_bitmap, sizeof(path_bitmap), "%s/bitmap.bin", PUNTO_MONTAJE); // por si no se acuerdan snprintf lo que hace es escribir en un string, en este caso path_bitmap. El string que se va a escribir es: el punto de montaje + /bitmap.bin
    snprintf(path_hash, sizeof(path_hash), "%s/blocks_hash_index.config", PUNTO_MONTAJE);
    snprintf(path_phys, sizeof(path_phys), "%s/physical_blocks", PUNTO_MONTAJE);
    snprintf(path_files, sizeof(path_files), "%s/files", PUNTO_MONTAJE);

    // Crear directorios base
    crear_directorio_si_no_existe(path_phys);
    crear_directorio_si_no_existe(path_files);

    // Calcular cantidad de bloques
    int cant_bloques = FS_SIZE / BLOCK_SIZE;

    // Crear bitmap.bin
    crear_bitmap_y_mmapear(path_bitmap, cant_bloques);

    // Crear blocks_hash_index.config vacío 
    FILE* hash = fopen(path_hash, "w");         // el fopen con "w" lo que hace es crear y abrir el archivo en modo escritura de texto
    fclose(hash);

    // Crear bloques fisicos
    for (int i = 0; i < cant_bloques; i++) {
        char block_path[512];
        snprintf(block_path, sizeof(block_path), "%s/block%04d.dat", path_phys, i);

        FILE* block = fopen(block_path, "wb");
        if (!block) {
            log_error(storage_logger, "Error al crear %s", block_path);
            exit(EXIT_FAILURE);
        }

        // Creamos un buffer lleno de ceros
        char* buffer = calloc(1, BLOCK_SIZE);

        // Para el bloque 0, llenamos con '0' en vez de ceros binarios (esto es para que al abrir el archivo en un editor de texto no aparezca vacío)
        if (i == 0){ // bloque 0 reservado para initial_file:BASE
            memset(buffer, '0', BLOCK_SIZE);   // memset llena el buffer con '0', BLOCK_SIZE veces
        }
        // Escribimos el bloque completo
        fwrite(buffer, 1, BLOCK_SIZE, block); // fwrite escribe en el archivo block, 1 byte, BLOCK_SIZE veces desde el buffer

        free(buffer);
        fclose(block);
    }
}

void crear_initial_file() {
    char path_initial[512];
    snprintf(path_initial, sizeof(path_initial), "%s/files/initial_file", PUNTO_MONTAJE);
    crear_directorio_si_no_existe(path_initial);

    // Crear Tag BASE
    char path_base[512];
    snprintf(path_base, sizeof(path_base), "%s/BASE", path_initial);
    crear_directorio_si_no_existe(path_base);

    // Crear metadata.config
    char path_meta[512];
    snprintf(path_meta, sizeof(path_meta), "%s/metadata.config", path_base);
    FILE* meta = fopen(path_meta, "w");
    fprintf(meta, "TAMANIO=%d\n", BLOCK_SIZE);
    fprintf(meta, "BLOCKS=[0]\n");
    fprintf(meta, "ESTADO=COMMITED\n");
    fclose(meta);

    // Crear logical_blocks + hard link
    char path_logical[512];
    snprintf(path_logical, sizeof(path_logical), "%s/logical_blocks", path_base);
    crear_directorio_si_no_existe(path_logical);

    char path_block0000[512], path_phys0000[512];
    snprintf(path_block0000, sizeof(path_block0000), "%s/000000.dat", path_logical);
    snprintf(path_phys0000, sizeof(path_phys0000), "%s/physical_blocks/block0000.dat", PUNTO_MONTAJE);
    link(path_phys0000, path_block0000);
}
