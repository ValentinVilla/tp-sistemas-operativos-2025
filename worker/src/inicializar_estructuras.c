#include "inicializar_estructuras.h"

void iniciar_worker(char* archivo_config) {
    worker_logger = log_create("worker.log", "Worker", 1, LOG_LEVEL_INFO);
    iniciar_config(archivo_config);
    inicializar_mutex();
}

void iniciar_config(char* ruta) {
    worker_config = config_create(ruta);
    
    if (worker_config == NULL) {
        log_error(worker_logger, "No se pudo cargar la configuración.");
        exit(EXIT_FAILURE);
    }
    
    IP_MASTER = config_get_string_value(worker_config, "IP_MASTER");
    PUERTO_MASTER = config_get_string_value(worker_config, "PUERTO_MASTER");
    LOG_LEVEL = config_get_string_value(worker_config, "LOG_LEVEL");
    PATH_QUERIES = config_get_string_value(worker_config, "PATH_QUERIES");
    
    IP_STORAGE = config_get_string_value(worker_config, "IP_STORAGE");
    PUERTO_STORAGE = config_get_string_value(worker_config, "PUERTO_STORAGE");

    TAM_MEMORIA = config_get_int_value(worker_config, "TAM_MEMORIA");
    RETARDO_MEMORIA = config_get_int_value(worker_config, "RETARDO_MEMORIA");
    ALGORITMO_REEMPLAZO = config_get_string_value(worker_config, "ALGORITMO_REEMPLAZO");

    log_info(worker_logger, "Configuración cargada exitosamente");
}

void inicializar_mutex() {
    pthread_mutex_init(&mx_ejecucion, NULL);
}