#include "storage.h"

t_log* storage_logger;
t_config* storage_config;
int socket_servidor;

char* PUERTO_ESCUCHA;
char* PUNTO_MONTAJE;
int FS_SIZE;         
int BLOCK_SIZE = 128;  // valor por defecto, se pisa con config

void iniciar_storage(char* archivo_config) {
    storage_logger = log_create("storage.log", "Storage", 1, LOG_LEVEL_INFO);
    iniciar_config(archivo_config);

    socket_servidor = iniciar_servidor(storage_logger, "Storage", PUERTO_ESCUCHA);
    if (socket_servidor == -1) {
        log_error(storage_logger, "No se pudo iniciar el servidor de Storage");
        exit(EXIT_FAILURE);
    }

    log_info(storage_logger, "Servidor Storage escuchando en puerto %s", PUERTO_ESCUCHA);
}

void iniciar_config(char* ruta) {
    storage_config = config_create(ruta);
    if (!storage_config) {
        log_error(storage_logger, "No se pudo abrir config de Storage");
        exit(EXIT_FAILURE);
    }


    PUERTO_ESCUCHA = config_get_string_value(storage_config, "PUERTO_ESCUCHA");
    PUNTO_MONTAJE = config_get_string_value(storage_config, "PUNTO_MONTAJE");

    // Construir path al superblock.config
    char path_superblock[512];
    snprintf(path_superblock, sizeof(path_superblock), "%s/superblock.config", PUNTO_MONTAJE);

    t_config* superblock = config_create(path_superblock);
    if (!superblock) {
        log_error(storage_logger, "No se pudo abrir config de superblock");
        exit(EXIT_FAILURE);
    }

    BLOCK_SIZE = config_get_int_value(superblock, "BLOCK_SIZE");
    FS_SIZE = config_get_int_value(superblock, "FS_SIZE");

    log_info(storage_logger, "Config cargada. Puerto: %s", PUERTO_ESCUCHA);
    log_info(storage_logger, "Superblock: FS_SIZE=%d, BLOCK_SIZE=%d", FS_SIZE, BLOCK_SIZE);

    config_destroy(superblock);
}

void esperar_conexiones() {
    while (1) {
        int socket_cliente = esperar_cliente(storage_logger, "Storage", socket_servidor);

        if (socket_cliente != -1) {
            log_info(storage_logger, "Nuevo Worker conectado");

            op_code codigo;
            if (recv(socket_cliente, &codigo, sizeof(op_code), MSG_WAITALL) <= 0) {
                log_error(storage_logger, "Error recibiendo op_code del Worker");
                close(socket_cliente);
                continue;
            }

            if (codigo == HANDSHAKE_WORKER) {
                t_buffer* buffer = recv_buffer(socket_cliente);
                int worker_id = extraer_int_de_buffer(buffer);

                log_info(storage_logger, "Handshake recibido de Worker ID=%d", worker_id);

                // Responder con BLOCK_SIZE
                t_buffer* buffer_resp = crear_buffer();
                add_int_to_buffer(buffer_resp, BLOCK_SIZE);

                t_paquete* paquete = crear_paquete(HANDSHAKE_WORKER, buffer_resp);
                enviar_paquete(paquete, socket_cliente);

                free(buffer);
                free(buffer_resp);
                free(paquete);
            } else {
                log_warning(storage_logger, "Mensaje inesperado en handshake: %d", codigo);
                close(socket_cliente);
            }
        }
    }
}
