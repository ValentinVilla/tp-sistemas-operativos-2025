#include "storage.h"

t_log *storage_logger;
t_config *storage_config;
int socket_servidor;

char *PUERTO_ESCUCHA;
char *PUNTO_MONTAJE;
int FS_SIZE;
int BLOCK_SIZE = 128; // valor por defecto, se pisa con config
int RETARDO_OPERACION;
int RETARDO_ACCESO_BLOQUE;

// DEFINICION GLOBALES BITMAP
t_bitarray* g_bitmap;
void* g_bitmap_mem;
int g_bitmap_fd;
int g_tamanio_bitmap;
pthread_mutex_t g_bitmap_mutex = PTHREAD_MUTEX_INITIALIZER;

void iniciar_storage(char *archivo_config)
{
    storage_logger = log_create("storage.log", "Storage", 1, LOG_LEVEL_INFO);
    iniciar_config(archivo_config);

    socket_servidor = iniciar_servidor(storage_logger, "Storage", PUERTO_ESCUCHA);
    if (socket_servidor == -1)
    {
        log_error(storage_logger, "No se pudo iniciar el servidor de Storage");
        exit(EXIT_FAILURE);
    }

    log_info(storage_logger, "Servidor Storage escuchando en puerto %s", PUERTO_ESCUCHA);
}

void iniciar_config(char *ruta)
{
    storage_config = config_create(ruta);
    if (!storage_config)
    {
        log_error(storage_logger, "No se pudo abrir config de Storage");
        exit(EXIT_FAILURE);
    }

    PUERTO_ESCUCHA = config_get_string_value(storage_config, "PUERTO_ESCUCHA");
    PUNTO_MONTAJE = config_get_string_value(storage_config, "PUNTO_MONTAJE");
    RETARDO_OPERACION = config_get_int_value(storage_config, "RETARDO_OPERACION");
    RETARDO_ACCESO_BLOQUE = config_get_int_value(storage_config, "RETARDO_ACCESO_BLOQUE");

    // Construir path al superblock.config
    char path_superblock[512];
    snprintf(path_superblock, sizeof(path_superblock), "%s/superblock.config", PUNTO_MONTAJE);

    t_config *superblock = config_create(path_superblock);
    if (!superblock)
    {
        log_error(storage_logger, "No se pudo abrir config de superblock");
        exit(EXIT_FAILURE);
    }

    BLOCK_SIZE = config_get_int_value(superblock, "BLOCK_SIZE");
    FS_SIZE = config_get_int_value(superblock, "FS_SIZE");

    log_info(storage_logger, "Config cargada. Puerto: %s", PUERTO_ESCUCHA);
    log_info(storage_logger, "Superblock: FS_SIZE=%d, BLOCK_SIZE=%d", FS_SIZE, BLOCK_SIZE);

    config_destroy(superblock);
}

void esperar_conexiones()
{
    while (1)
    {
        int socket_cliente = esperar_cliente(storage_logger, "Storage", socket_servidor);

        if (socket_cliente != -1)
        {
            log_info(storage_logger, "Nuevo Worker conectado");

            pthread_t hilo_worker;
            int *socket_cliente_puntero = malloc(sizeof(int));
            *socket_cliente_puntero = socket_cliente;

            pthread_create(&hilo_worker, NULL, (void *)atender_worker, socket_cliente_puntero);
            pthread_detach(hilo_worker);
        }
    }
}

void atender_worker(void *arg)
{
    int socket_cliente = *((int *)arg);
    free(arg);

    while (1)
    {
        op_code codigo;
        if (recv(socket_cliente, &codigo, sizeof(op_code), MSG_WAITALL) <= 0)
        {
            log_warning(storage_logger, "Worker desconectado");
            close(socket_cliente);
            break;
        }

        t_buffer *buffer = recv_buffer(socket_cliente);

        switch (codigo)
        {

        case HANDSHAKE_WORKER:
        {
            int worker_id = extraer_int_de_buffer(buffer);
            log_info(storage_logger, "Handshake recibido de Worker ID=%d", worker_id);

            enviar_respuesta(BLOCK_SIZE, socket_cliente, HANDSHAKE_WORKER);
            break;
        }

        case OP_CREATE_FILE:
        {
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *nombreFile = extraer_string_de_buffer(buffer);
            char *tagFile = extraer_string_de_buffer(buffer);

            usleep(RETARDO_OPERACION * 1000);

            if (!crear_archivo_en_files(query_id, nombreFile, tagFile))
            {
                log_error(storage_logger, "##%d - Error al crear File:Tag %s:%s", query_id, nombreFile, tagFile);
                enviar_respuesta(-1, socket_cliente, OP_CREATE_FILE);
                free(nombreFile);
                free(tagFile);
                break;
            }

            enviar_respuesta(0, socket_cliente, OP_CREATE_FILE);

            free(nombreFile);
            free(tagFile);
            break;
        }

        case OP_TRUNCATE_FILE:
        {
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *nombreFile = extraer_string_de_buffer(buffer);
            char *tagFile = extraer_string_de_buffer(buffer);
            int nuevoTamanio = extraer_int_de_buffer(buffer);

            usleep(RETARDO_OPERACION * 1000);

            if (!truncar_file_tag(query_id, nombreFile, tagFile, nuevoTamanio))
            {
                log_error(storage_logger, "##%d - Error al truncar File:Tag %s:%s", query_id, nombreFile, tagFile);
                enviar_respuesta(-1, socket_cliente, OP_TRUNCATE_FILE);
                free(nombreFile);
                free(tagFile);
                break;
            }

            enviar_respuesta(0, socket_cliente, OP_TRUNCATE_FILE);

            free(nombreFile);
            free(tagFile);
            break;
        }

        case OP_TAG_FILE:
        {
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *nombreFile = extraer_string_de_buffer(buffer);
            char *tagOrigen = extraer_string_de_buffer(buffer);
            char *tagDestino = extraer_string_de_buffer(buffer);

            usleep(RETARDO_OPERACION * 1000);

            if (!tag_file(query_id, nombreFile, tagOrigen, tagDestino))
            {
                log_error(storage_logger, "##%d - Error al crear Tag %s:%s", query_id, nombreFile, tagDestino);
                enviar_respuesta(-1, socket_cliente, OP_TAG_FILE);
                free(nombreFile);
                free(tagOrigen);
                free(tagDestino);
                break;
            }

            enviar_respuesta(0, socket_cliente, OP_TAG_FILE);

            free(nombreFile);
            free(tagOrigen);
            free(tagDestino);
            break;
        }
        case OP_COMMIT_TAG:
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *nombreFile = extraer_string_de_buffer(buffer);
            char *tagFile = extraer_string_de_buffer(buffer);

            if (!commit_tag(query_id, nombreFile, tagFile))
            {
                log_error(storage_logger, "##%d - Error al commitear Tag %s:%s", query_id, nombreFile, tagFile);
                enviar_respuesta(-1, socket_cliente, OP_COMMIT_TAG);
                free(nombreFile);
                free(tagFile);
                break;
            }
            
            enviar_respuesta(0, socket_cliente, OP_COMMIT_TAG);

            free(nombreFile);
            free(tagFile);    
            break;

        case OP_WRITE_BLOCK:
            /*
             * ✍️ Escritura de bloque lógico
             * Recibe: File:Tag, número de bloque lógico, contenido.
             * Pasos:
             * 1. Validar que File:Tag exista y no esté COMMITED.
             * 2. Validar que el bloque esté asignado.
             * 3. Si el bloque físico no está referenciado por nadie más → escribir directamente.
             *    Si está compartido → copiar contenido a un nuevo bloque físico y actualizar referencia.
             * 4. Aplicar RETARDO_OPERACION + RETARDO_ACCESO_BLOQUE.
             */
            char *fileName = extraer_string_de_buffer(buffer);
            char *tagName    = extraer_string_de_buffer(buffer);
            int direccion_base = extraer_int_de_buffer(buffer); // en bytes
            int length = extraer_int_de_buffer(buffer);
            char *contenido  = extraer_de_buffer(buffer); // contenido de 'length' bytes

            // aplicar retardo de operacion (chequear)
            // usleep(RETARDO_OPERACION * 1000);

            bool ok = escribir_file_tag(0 /*query_id*/, fileName, tagName, (size_t)direccion_base, contenido, (size_t)length);

            free(fileName);
            free(tagName);
            free(contenido);

            if (ok) {
                enviar_respuesta(200, socket_cliente, OP_WRITE_BLOCK);
            } else {
                enviar_respuesta(-1, socket_cliente, OP_WRITE_BLOCK);
            }

            break;

        case OP_READ_BLOCK:
            /*
             * 📖 Lectura de bloque lógico
             * Recibe: File:Tag, número de bloque lógico.
             * Pasos:
             * 1. Validar existencia.
             * 2. Leer contenido del bloque físico correspondiente.
             * 3. Aplicar RETARDO_OPERACION + RETARDO_ACCESO_BLOQUE.
             * 4. Enviar contenido al Worker.
             */

            
            enviar_respuesta(200, socket_cliente, OP_READ_BLOCK);

            break;

        case OP_DELETE_TAG:
            /*
             * 🗑️ Eliminar un Tag
             * Recibe: File:Tag
             * Pasos:
             * 1. Validar existencia.
             * 2. Eliminar directorio correspondiente.
             * 3. Liberar bloques físicos no referenciados por otros.
             * 4. Actualizar bitmap.
             * 5. Aplicar RETARDO_OPERACION.
             */


            // Enviamos el OK
            enviar_respuesta(200, socket_cliente, OP_DELETE_TAG);

            break;

        default:
            log_warning(storage_logger, "Código de operación desconocido: %d", codigo);
            break;
        }
        free(buffer);
    }
}

void enviar_respuesta(int respuesta, int socket_cliente, int tipo_operacion) {
    t_buffer *buffer_resp = crear_buffer();
    add_int_to_buffer(buffer_resp, respuesta);  // Agregamos el código de respuesta al buffer

    // Creamos el paquete con la respuesta
    t_paquete *paquete_resp = crear_paquete(tipo_operacion, buffer_resp);

    // Enviamos el paquete al cliente
    enviar_paquete(paquete_resp, socket_cliente);

    // Liberamos los recursos para evitar fugas de memoria
    free(buffer_resp);
    free(paquete_resp);
}

void liberar_bloque_fisico(int nro_bloque)
{
    char path_fisico[PATH_MAX];
    snprintf(path_fisico, sizeof(path_fisico),
             "%s/physical_blocks/block%04d.dat", PUNTO_MONTAJE, nro_bloque);

    struct stat st;
    if (stat(path_fisico, &st) == -1)
    {
        log_error(storage_logger, "Error al hacer stat() del bloque físico %d: %s",
                  nro_bloque, strerror(errno));
        return;
    }

    // Solo liberar si queda 1 link (el archivo físico en sí)
    if (st.st_nlink > 1)
    {
        log_info(storage_logger,
                 "Bloque físico %d sigue en uso (nlink=%ld). No se libera.",
                 nro_bloque, st.st_nlink);
        return;
    }

    // Borrar el archivo físico
    if (unlink(path_fisico) == -1)
    {
        log_error(storage_logger, "Error al eliminar bloque físico %d: %s",
                  nro_bloque, strerror(errno));
        return;
    }

    // Actualizar bitmap
    pthread_mutex_lock(&g_bitmap_mutex);

    if (bitarray_test_bit(g_bitmap, nro_bloque))
    {
        bitarray_clean_bit(g_bitmap, nro_bloque);
        msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC);
        log_info(storage_logger, "Bloque Físico Liberado y marcado libre: %d", nro_bloque);
    }
    else
    {
        log_warning(storage_logger,
                    "Se intentó liberar el bloque %d, pero ya estaba libre.", nro_bloque);
    }

    pthread_mutex_unlock(&g_bitmap_mutex);
}
