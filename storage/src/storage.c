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
t_bitarray *g_bitmap;
void *g_bitmap_mem;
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

            char* error_msg = NULL;
            if (!crear_archivo_en_files(query_id, nombreFile, tagFile, &error_msg))
            {
                log_error(storage_logger, "##%d - Error al crear File:Tag %s:%s - %s",
                         query_id, nombreFile, tagFile, error_msg ? error_msg : "Sin detalles");
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_CREATE_FILE);
                if (error_msg) free(error_msg);
                free(nombreFile);
                free(tagFile);
                break;
            }

            enviar_respuesta_con_mensaje(0, NULL, socket_cliente, OP_CREATE_FILE);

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

            char* error_msg = NULL;
            if (!truncar_file_tag(query_id, nombreFile, tagFile, nuevoTamanio, &error_msg))
            {
                log_error(storage_logger, "##%d - Error al truncar File:Tag %s:%s - %s",
                         query_id, nombreFile, tagFile, error_msg ? error_msg : "Sin detalles");
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_TRUNCATE_FILE);
                if (error_msg) free(error_msg);
                free(nombreFile);
                free(tagFile);
                break;
            }

            enviar_respuesta_con_mensaje(0, NULL, socket_cliente, OP_TRUNCATE_FILE);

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

            char* error_msg = NULL;
            if (!tag_file(query_id, nombreFile, tagOrigen, tagDestino, &error_msg))
            {
                log_error(storage_logger, "##%d - Error al crear Tag %s:%s - %s",
                         query_id, nombreFile, tagDestino, error_msg ? error_msg : "Sin detalles");
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_TAG_FILE);
                if (error_msg) free(error_msg);
                free(nombreFile);
                free(tagOrigen);
                free(tagDestino);
                break;
            }

            enviar_respuesta_con_mensaje(0, NULL, socket_cliente, OP_TAG_FILE);

            free(nombreFile);
            free(tagOrigen);
            free(tagDestino);
            break;
        }
        case OP_COMMIT_TAG:
        {
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *nombreFile = extraer_string_de_buffer(buffer);
            char *tagFile = extraer_string_de_buffer(buffer);

            char* error_msg = NULL;
            if (!commit_tag(query_id, nombreFile, tagFile, &error_msg))
            {
                log_error(storage_logger, "##%d - Error al commitear Tag %s:%s - %s",
                         query_id, nombreFile, tagFile, error_msg ? error_msg : "Sin detalles");
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_COMMIT_TAG);
                if (error_msg) free(error_msg);
                free(nombreFile);
                free(tagFile);
                break;
            }

            enviar_respuesta_con_mensaje(0, NULL, socket_cliente, OP_COMMIT_TAG);

            free(nombreFile);
            free(tagFile);
        }
        break;

        case OP_WRITE_BLOCK:
        {

            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *fileName = extraer_string_de_buffer(buffer);
            char *tagName = extraer_string_de_buffer(buffer);
            int direccion_base = extraer_int_de_buffer(buffer);
            char *contenido = extraer_de_buffer(buffer);

            int logical_block_index = 0;
            if (direccion_base >= 0)
                logical_block_index = direccion_base / BLOCK_SIZE;

            char* error_msg = NULL;
            if (!escribir_file_tag(query_id, fileName, tagName, logical_block_index, contenido, &error_msg))
            {
                log_error(storage_logger, "##%d - Error al escribir: %s:%s - %s",
                         query_id, fileName, tagName, error_msg ? error_msg : "Sin detalles");
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_WRITE_BLOCK);
                if (error_msg) free(error_msg);
                free(fileName);
                free(tagName);
                free(contenido);
                break;
            }

            enviar_respuesta_con_mensaje(0, NULL, socket_cliente, OP_WRITE_BLOCK);

            free(fileName);
            free(tagName);
            free(contenido);

            break;
        }

         case OP_READ_BLOCK:
        {
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *fileName = extraer_string_de_buffer(buffer);
            char *tagName = extraer_string_de_buffer(buffer);
            int direccion_base = extraer_int_de_buffer(buffer);

            int logical_block_index = direccion_base / BLOCK_SIZE;

            log_info(storage_logger, "##%d - OP_READ_BLOCK SOLICITUD: %s:%s bloque_logico=%d (direccion=%d)",
                     query_id, fileName, tagName, logical_block_index, direccion_base);

            // Crear buffer para el contenido
            char *contenido = malloc(BLOCK_SIZE);
            if (!contenido)
            {
                char* error_msg = strdup("Error al alocar memoria para lectura");
                log_error(storage_logger, "##%d - %s", query_id, error_msg);
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_READ_BLOCK);
                free(error_msg);
                free(fileName);
                free(tagName);
                break;
            }

            // Leer el contenido
            char* error_msg = NULL;
            bool exito = leer_file_tag(query_id, fileName, tagName, logical_block_index, contenido, BLOCK_SIZE, &error_msg);

            if (!exito)
            {
                log_error(storage_logger, "##%d - Error al leer: %s:%s bloque=%d - %s",
                          query_id, fileName, tagName, logical_block_index, error_msg ? error_msg : "Sin detalles");
                enviar_respuesta_con_mensaje(-1, error_msg, socket_cliente, OP_READ_BLOCK);
                if (error_msg) free(error_msg);
                free(contenido);
                free(fileName);
                free(tagName);
                break;
            }

            log_info(storage_logger, "##%d - Bloque Lógico Leído %s:%s - Bloque: %d - Primeros 16 bytes: [%.16s]",
                     query_id, fileName, tagName, logical_block_index, contenido);

            t_buffer *resp_buffer = crear_buffer();
            add_int_to_buffer(resp_buffer, 0); 
            add_string_to_buffer(resp_buffer, ""); 
            add_to_buffer(resp_buffer, contenido, BLOCK_SIZE); 
            t_paquete *paquete_resp = crear_paquete(OP_READ_BLOCK, resp_buffer);
            enviar_paquete(paquete_resp, socket_cliente);

            log_info(storage_logger, "##%d - OP_READ_BLOCK: Bloque enviado correctamente al Worker", query_id);

            free(contenido);
            free(fileName);
            free(tagName);
            free(resp_buffer);
            free(paquete_resp);
            break;
        }
        
        case OP_DELETE_TAG:
        {
            uint32_t query_id = extraer_uint32_de_buffer(buffer);
            char *fileName = extraer_string_de_buffer(buffer);
            char *tagName = extraer_string_de_buffer(buffer);

            log_info(storage_logger, "##%d - OP_DELETE_TAG: %s:%s (eliminando todo el tag)",
                     query_id, fileName, tagName);

            bool exito = eliminar_tag_completo(query_id, fileName, tagName);

            int status_code = exito ? 0 : -1;
            t_buffer *resp_buffer = crear_buffer();
            add_int_to_buffer(resp_buffer, status_code);

            t_paquete *paquete_resp = crear_paquete(OP_DELETE_TAG, resp_buffer);
            enviar_paquete(paquete_resp, socket_cliente);

            if (!exito)
            {
                log_error(storage_logger, "##%d - Error al eliminar tag: %s:%s",
                          query_id, fileName, tagName);
            }
            else
            {
                log_info(storage_logger, "##%d - Tag eliminado exitosamente: %s:%s",
                         query_id, fileName, tagName);
            }

            free(fileName);
            free(tagName);
            free(resp_buffer->stream);
            free(resp_buffer);
            free(paquete_resp);

            break;
        }

        default:
            log_warning(storage_logger, "Código de operación desconocido: %d", codigo);
            break;
        }
        free(buffer);
    }
}

void enviar_respuesta(int respuesta, int socket_cliente, int tipo_operacion)
{
    t_buffer *buffer_resp = crear_buffer();
    add_int_to_buffer(buffer_resp, respuesta); // Agregamos el código de respuesta al buffer

    // Creamos el paquete con la respuesta
    t_paquete *paquete_resp = crear_paquete(tipo_operacion, buffer_resp);

    // Enviamos el paquete al cliente
    enviar_paquete(paquete_resp, socket_cliente);

    // Liberamos los recursos para evitar fugas de memoria
    free(buffer_resp);
    free(paquete_resp);
}

void enviar_respuesta_con_mensaje(int respuesta, const char* mensaje_error, int socket_cliente, int tipo_operacion)
{
    t_buffer *buffer_resp = crear_buffer();
    add_int_to_buffer(buffer_resp, respuesta); // Código de respuesta

    // Si hay error, agregar mensaje descriptivo
    if (respuesta != 0 && mensaje_error != NULL) {
        add_string_to_buffer(buffer_resp, (char*)mensaje_error);
    } else {
        add_string_to_buffer(buffer_resp, ""); // String vacío para casos exitosos
    }

    t_paquete *paquete_resp = crear_paquete(tipo_operacion, buffer_resp);
    enviar_paquete(paquete_resp, socket_cliente);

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

    // Solo liberar si queda 1 link (el archivo físico en sí, sin hard links lógicos)
    if (st.st_nlink > 1)
    {
        log_info(storage_logger,
                 "Bloque físico %d sigue en uso (nlink=%ld). No se libera.",
                 nro_bloque, st.st_nlink);
        return;
    }

    // NO borramos el archivo físico, solo lo marcamos como libre en el bitmap
    // El archivo físico permanece en disco para ser reutilizado

    // Actualizar bitmap
    pthread_mutex_lock(&g_bitmap_mutex);

    if (bitarray_test_bit(g_bitmap, nro_bloque))
    {
        bitarray_clean_bit(g_bitmap, nro_bloque);
        msync(g_bitmap_mem, g_tamanio_bitmap, MS_SYNC);
        log_info(storage_logger, "Bloque Físico %d marcado como libre (archivo conservado)", nro_bloque);
    }
    else
    {
        log_warning(storage_logger,
                    "Se intentó liberar el bloque %d, pero ya estaba libre.", nro_bloque);
    }

    pthread_mutex_unlock(&g_bitmap_mutex);
}