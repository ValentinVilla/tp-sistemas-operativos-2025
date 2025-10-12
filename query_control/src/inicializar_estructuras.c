#include "inicializar_estructuras.h"

void iniciar_qc(char* ruta_config) {
    qc_logger = log_create("qc.log", "QC", 1, LOG_LEVEL_INFO);
    iniciar_config(ruta_config);
}

void iniciar_config(char* ruta) {
    qc_config = config_create(ruta);
    
    if (qc_config == NULL) {
        log_error(qc_logger, "No se pudo cargar la configuración.");
        exit(EXIT_FAILURE);
    }
    
    IP_MASTER = config_get_string_value(qc_config, "IP_MASTER");
    PUERTO_MASTER = config_get_string_value(qc_config, "PUERTO_MASTER");
    LOG_LEVEL = config_get_string_value(qc_config, "LOG_LEVEL");
    
    log_info(qc_logger, "Configuración cargada exitosamente");
}