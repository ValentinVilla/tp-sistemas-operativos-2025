#include "gestor_qc.h"

// VARIABLES GLOBALES
t_log* qc_logger;
t_config* qc_config;
int socket_master;

char* IP_MASTER;
char* PUERTO_MASTER;
char* LOG_LEVEL;

char* archivo_config;
char* archivo_query;
int prioridad;

void procesar_argumentos(int argc, char* argv[]) {
    if (argc < 4) {
        printf("Uso: %s [archivo_config] [archivo_query] [prioridad]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    
    archivo_config = argv[1];
    archivo_query = argv[2];
    prioridad = atoi(argv[3]);
}

void conectar_al_master() {
    socket_master = crear_conexion(qc_logger, "QC", IP_MASTER, PUERTO_MASTER);
    
    if (socket_master == -1) {
        log_error(qc_logger, "Error al conectar con el Master");
        exit(EXIT_FAILURE);
    }
    
    log_info(qc_logger, "## Conexión al Master exitosa. IP: %s, Puerto: %s", 
             IP_MASTER, PUERTO_MASTER);
}

void enviar_solicitud_query() {
    t_buffer* buffer = crear_buffer();
    add_string_to_buffer(buffer, archivo_query);
    add_int_to_buffer(buffer, prioridad);
    
    t_paquete* paquete = crear_paquete(HANDSHAKE_QC, buffer);
    enviar_paquete(paquete, socket_master);
    
    log_info(qc_logger, "## Solicitud de ejecución de Query: %s, prioridad: %d", 
             archivo_query, prioridad);
    
    free(buffer);
    free(paquete);
}

void procesar_mensajes_master() {
    op_code mensaje;
    
    while (1) {
        if (recv(socket_master, &mensaje, sizeof(op_code), 0) <= 0) {
            log_error(qc_logger, "Conexión con Master perdida");
            break;
        }
        
        switch (mensaje) {
            case MENSAJE_LECTURA: {
                t_buffer* buffer = recv_buffer(socket_master);
                
                if (!buffer) {
                    log_error(qc_logger, "Error al recibir buffer MENSAJE_LECTURA");
                    break;
                }
                
                uint32_t query_id = extraer_uint32_de_buffer(buffer);
                char* mensaje_lectura = extraer_string_de_buffer(buffer);
                
                // El formato esperado del worker debería incluir File:Tag
                // Por ahora, mostrar el mensaje completo
                log_info(qc_logger, "## Lectura realizada: %s", mensaje_lectura);
                
                free(mensaje_lectura);
                free(buffer);
                break;
            }
            
            case QUERY_TERMINADA: {
                t_buffer* buffer = recv_buffer(socket_master);
                
                if (!buffer) {
                    log_error(qc_logger, "Error al recibir buffer QUERY_TERMINADA");
                    break;
                }
                
                uint32_t query_id = extraer_uint32_de_buffer(buffer);
                char* resultado = extraer_string_de_buffer(buffer);

              
                if (strstr(resultado, "Error") != NULL) {
                    log_info(qc_logger, "## Query Finalizada - Finalizada con ERROR");
                } else {
                    log_info(qc_logger, "## Query Finalizada - Ejecutada exitosamente");
                }
                log_info(qc_logger, "Resultado: %s", resultado);
                
                free(resultado);
                free(buffer);
                
                // Query finalizada, cerramos socket
                close(socket_master);
                return;
            }
            
            case AVISO_FINALIZACION: {
                log_info(qc_logger, "## Query Finalizada - Cancelada por desconexión");
                
                // Query cancelada, cerramos socket
                close(socket_master);
                return;
            }
            
            default:
                log_warning(qc_logger, "Mensaje desconocido recibido del Master: %d", mensaje);
                break;
        }
    }
}