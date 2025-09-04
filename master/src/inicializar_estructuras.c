#include "inicializar_estructuras.h"

void iniciar_master(char *ruta_config){
    master_logger = log_create("master.log","Master", 1, LOG_LEVEL_INFO);
    iniciar_config(ruta_config);
    inicializar_listas();
    void inicializar_mutex();
}

void iniciar_config(char* ruta){
    master_config = config_create(ruta);
	
	if(master_config ==  NULL){
		log_info(master_logger,  "No se pudo cargar la config.");
		return;
	}
    PUERTO_ESCUCHA = config_get_string_value(master_config, "PUERTO_ESCUCHA");
    ALGORITMO_PLANIFICACION = config_get_string_value(master_config, "ALGORITMO_PLANIFICACION");
    TIEMPO_AGING = config_get_string_value(master_config, "TIEMPO_AGING");
    LOG_LEVEL = config_get_string_value(master_config, "LOG_LEVEL");
    log_info(master_logger, "Config iniciado");
}

void inicializar_listas(){
    lista_ready = list_create();
    lista_exec = list_create();
    lista_exit = list_create();
    workers_conectados = list_create();
}

void inicializar_mutex(){
	pthread_mutex_init(&mx_exec, NULL);
    pthread_mutex_init(&mx_ready, NULL);
    pthread_mutex_init(&mx_exit, NULL);
    pthread_mutex_init(&mx_workers, NULL);
    pthread_mutex_init(&mx_query_id, NULL);
}