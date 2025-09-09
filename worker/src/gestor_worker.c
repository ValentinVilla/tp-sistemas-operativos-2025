#include "gestor_worker.h"

// VARIABLES GLOBALES
t_log* worker_logger;
t_config* worker_config;
int socket_master;

// CONFIG
char* IP_MASTER;
char* PUERTO_MASTER;
char* LOG_LEVEL;

// PARAMETROS DE EJECUCION
char* archivo_config;
int worker_id;

// ESTADO DE EJECUCION
bool ejecutando_query = false;
uint32_t query_actual_id = 0;
int pc_actual = 0;
pthread_mutex_t mx_ejecucion;

void procesar_argumentos(int argc, char* argv[]) {
    if (argc < 3) {
        printf("Uso: %s [archivo_config] [worker_id]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    
    archivo_config = argv[1];
    worker_id = atoi(argv[2]);
}

void conectar_al_master() {
    socket_master = crear_conexion(worker_logger, "Worker", IP_MASTER, PUERTO_MASTER);
    
    if (socket_master == -1) {
        log_error(worker_logger, "Error al conectar con el Master");
        exit(EXIT_FAILURE);
    }
    
    // Enviar HANDSHAKE_WORKER
    t_buffer* buffer = crear_buffer();
    add_string_to_buffer(buffer, archivo_config);
    add_int_to_buffer(buffer, worker_id);
    
    t_paquete* paquete = crear_paquete(HANDSHAKE_WORKER, buffer);
    enviar_paquete(paquete, socket_master);
    
    log_info(worker_logger, "Conexión al Master exitosa. Worker ID: %d", worker_id);
    
    free(buffer);
    free(paquete);
}

void procesar_mensajes_master() {
    op_code mensaje;
    
    while (1) {
        if (recv(socket_master, &mensaje, sizeof(op_code), 0) <= 0) {
            log_error(worker_logger, "Conexión con Master perdida");
            break;
        }
        
        switch (mensaje) {
            case EJECUTAR_QUERY: {
                t_buffer* buffer = recv_buffer(socket_master);
                
                if (!buffer) {
                    log_error(worker_logger, "Error al recibir buffer EJECUTAR_QUERY");
                    break;
                }
                
                uint32_t query_id = extraer_int_de_buffer(buffer);
                char* path_query = extraer_string_de_buffer(buffer);
                int pc_inicial = extraer_int_de_buffer(buffer);
                
                log_info(worker_logger, "## Query %d: Se recibe la Query. El path de operaciones es: %s", 
                         query_id, path_query);
                
                // Iniciar ejecución en hilo separado
                pthread_t hilo_ejecucion;
                
                // Crear estructura para pasar datos al hilo
                typedef struct {
                    uint32_t query_id;
                    char* path_query;
                    int pc_inicial;
                } datos_query_t;
                
                datos_query_t* datos = malloc(sizeof(datos_query_t));
                datos->query_id = query_id;
                datos->path_query = strdup(path_query);
                datos->pc_inicial = pc_inicial;
                
                pthread_create(&hilo_ejecucion, NULL, (void*)simular_ejecucion_query, datos);
                pthread_detach(hilo_ejecucion);
                
                free(path_query);
                free(buffer);
                break;
            }
            
            case DESALOJAR_QUERY: {
                t_buffer* buffer = recv_buffer(socket_master);
                
                if (!buffer) {
                    log_error(worker_logger, "Error al recibir buffer DESALOJAR_QUERY");
                    break;
                }
                
                uint32_t query_id = extraer_int_de_buffer(buffer);
                
                pthread_mutex_lock(&mx_ejecucion);
                
                if (ejecutando_query && query_actual_id == query_id) {
                    log_info(worker_logger, "## Query %d: Desalojada por pedido del Master", query_id);
                    
                    // Responder con PC actual
                    t_buffer* buffer_respuesta = crear_buffer();
                    add_int_to_buffer(buffer_respuesta, pc_actual);
                    
                    t_paquete* paquete_respuesta = crear_paquete(RESPUESTA_DESALOJO, buffer_respuesta);
                    enviar_paquete(paquete_respuesta, socket_master);
                    
                    // Marcar como no ejecutando
                    ejecutando_query = false;
                    
                    free(buffer_respuesta);
                    free(paquete_respuesta);
                }
                
                pthread_mutex_unlock(&mx_ejecucion);
                
                free(buffer);
                break;
            }
            
            case AVISO_FINALIZACION: {
                t_buffer* buffer = recv_buffer(socket_master);
                
                uint32_t query_id = extraer_int_de_buffer(buffer);
                
                pthread_mutex_lock(&mx_ejecucion);
                
                if (ejecutando_query && query_actual_id == query_id) {
                    log_info(worker_logger, "Query %d: Cancelada por Master", query_id);
                    ejecutando_query = false;
                }
                
                pthread_mutex_unlock(&mx_ejecucion);
                
                free(buffer);
                break;
            }
            
            default:
                log_warning(worker_logger, "Mensaje desconocido recibido del Master: %d", mensaje);
                break;
        }
    }
}

void simular_ejecucion_query(void* arg) {
    typedef struct {
        uint32_t query_id;
        char* path_query;
        int pc_inicial;
    } datos_query_t;
    
    datos_query_t* datos = (datos_query_t*)arg;
    uint32_t query_id = datos->query_id;
    char* path_query = datos->path_query;
    int pc_inicial = datos->pc_inicial;
    
    pthread_mutex_lock(&mx_ejecucion);
    ejecutando_query = true;
    query_actual_id = query_id;
    pc_actual = pc_inicial;
    pthread_mutex_unlock(&mx_ejecucion);
    
    log_info(worker_logger, "Query %d: Iniciando simulación desde PC %d", query_id, pc_inicial);
    
    // Simular 10 instrucciones como máximo
    int max_instrucciones = 10;
    
    for (int i = pc_inicial; i < max_instrucciones; i++) {
        pthread_mutex_lock(&mx_ejecucion);
        
        // Verificar si fue desalojada
        if (!ejecutando_query) {
            pthread_mutex_unlock(&mx_ejecucion);
            log_info(worker_logger, "Query %d: Ejecución interrumpida en PC %d", query_id, i);
            goto cleanup;
        }
        
        pc_actual = i;
        pthread_mutex_unlock(&mx_ejecucion);
        
        // Simular instrucción
        char instruccion_fake[100];
        sprintf(instruccion_fake, "SIMULACION_INSTRUCCION_%d", i);
        
        log_info(worker_logger, "## Query %d: FETCH - Program Counter: %d - %s", 
                 query_id, i, instruccion_fake);
        
        // Simular retardo de ejecución (1 segundo por instrucción)
        sleep(1);
        
        log_info(worker_logger, "## Query %d: - Instrucción realizada: %s", 
                 query_id, instruccion_fake);
        
        // Cada 3 instrucciones, enviar un mensaje de lectura fake
        if (i % 3 == 0) {
            char mensaje_lectura[200];
            sprintf(mensaje_lectura, "Archivo File%d:Tag%d, contenido: DATOS_SIMULADOS_%d", 
                    i, i, i);
            
            t_buffer* buffer_lectura = crear_buffer();
            add_uint32_to_buffer(buffer_lectura, query_id);
            add_string_to_buffer(buffer_lectura, mensaje_lectura);
            
            t_paquete* paquete_lectura = crear_paquete(MENSAJE_LECTURA, buffer_lectura);
            enviar_paquete(paquete_lectura, socket_master);
            
            log_info(worker_logger, "Query %d: Envío mensaje de lectura al Master", query_id);
            
            free(buffer_lectura);
            free(paquete_lectura);
        }
    }
    
    // Si llegamos aquí, la query terminó exitosamente
    pthread_mutex_lock(&mx_ejecucion);
    if (ejecutando_query) {
        ejecutando_query = false;
        
        // Enviar finalización al Master
        char resultado[100];
        sprintf(resultado, "Query %d ejecutada exitosamente con %d instrucciones", 
                query_id, max_instrucciones);
        
        t_buffer* buffer_resultado = crear_buffer();
        add_uint32_to_buffer(buffer_resultado, query_id);
        add_string_to_buffer(buffer_resultado, resultado);
        
        t_paquete* paquete_resultado = crear_paquete(QUERY_TERMINADA, buffer_resultado);
        enviar_paquete(paquete_resultado, socket_master);
        
        log_info(worker_logger, "Query %d: Finalizada exitosamente", query_id);
        
        free(buffer_resultado);
        free(paquete_resultado);
    }
    pthread_mutex_unlock(&mx_ejecucion);
    
cleanup:
    free(datos->path_query);
    free(datos);
}