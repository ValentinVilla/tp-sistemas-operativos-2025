#include "gestor_worker.h"

// VARIABLES GLOBALES
t_log* worker_logger;
t_config* worker_config;
int socket_master;

// CONFIG
char* IP_MASTER;
char* PUERTO_MASTER;
char* LOG_LEVEL;
char* PATH_QUERIES;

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
                
                pthread_create(&hilo_ejecucion, NULL, (void*)ejecutar_query, datos);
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

// ===== FUNCIONES DE EJECUCION DE QUERIES =====

void ejecutar_query(void* arg) {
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
    
    // Cargar archivo .query
    int total_lineas;
    char** lineas = cargar_archivo_query(path_query, &total_lineas);
    
    if (lineas == NULL) {
        log_error(worker_logger, "Query %d: Error al cargar archivo %s", query_id, path_query);
        goto cleanup;
    }
    
    log_info(worker_logger, "Query %d: Iniciando ejecución desde PC %d", query_id, pc_inicial);
    
    // Ejecutar desde PC inicial hasta END o desalojo
    for (int i = pc_inicial; i < total_lineas; i++) {
        pthread_mutex_lock(&mx_ejecucion);
        
        // Verificar si fue desalojada
        if (!ejecutando_query) {
            pthread_mutex_unlock(&mx_ejecucion);
            log_info(worker_logger, "Query %d: Ejecución interrumpida en PC %d", query_id, i);
            goto cleanup_lineas;
        }
        
        pc_actual = i;
        pthread_mutex_unlock(&mx_ejecucion);
        
        // FETCH de la instrucción
        log_info(worker_logger, "## Query %d: FETCH - Program Counter: %d - %s", 
                 query_id, i, lineas[i]);
        
        // Parsear y ejecutar instrucción
        instruccion_t inst = parsear_instruccion(lineas[i]);
        
        if (inst.tipo == INST_UNKNOWN) {
            log_error(worker_logger, "Query %d: Instrucción desconocida en PC %d: %s", 
                     query_id, i, lineas[i]);
            continue;
        }
        
        // Ejecutar instrucción
        ejecutar_instruccion(&inst, query_id);
        
        log_info(worker_logger, "## Query %d: - Instrucción realizada: %s", 
                 query_id, lineas[i]);
        
        // Si es END, terminar ejecución
        if (inst.tipo == INST_END) {
            liberar_instruccion(&inst);
            break;
        }
        
        liberar_instruccion(&inst);
        
        // Simular retardo de ejecución (1 segundo por instrucción)
        sleep(1);
    }
    
    // Si llegamos aquí, la query terminó exitosamente
    pthread_mutex_lock(&mx_ejecucion);
    if (ejecutando_query) {
        ejecutando_query = false;
        
        // Enviar finalización al Master
        char resultado[100];
        sprintf(resultado, "Query %d ejecutada exitosamente con %d instrucciones", 
                query_id, total_lineas);
        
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
    
cleanup_lineas:
    // Liberar memoria de líneas
    for (int i = 0; i < total_lineas; i++) {
        free(lineas[i]);
    }
    free(lineas);
    
cleanup:
    free(datos->path_query);
    free(datos);
}

// ===== FUNCIONES DE PARSER =====

char** cargar_archivo_query(char* path_query, int* total_lineas) {
    // Construir path completo
    char path_completo[512];
    snprintf(path_completo, sizeof(path_completo), "%s/%s", PATH_QUERIES, path_query);
    
    FILE* archivo = fopen(path_completo, "r");
    if (archivo == NULL) {
        log_error(worker_logger, "Error al abrir archivo: %s", path_completo);
        return NULL;
    }
    
    // Contar líneas
    char buffer[512];
    int lineas = 0;
    while (fgets(buffer, sizeof(buffer), archivo)) {
        lineas++;
    }
    
    if (lineas == 0) {
        fclose(archivo);
        return NULL;
    }
    
    // Asignar memoria para líneas
    char** resultado = malloc(lineas * sizeof(char*));
    
    // Volver al inicio del archivo
    rewind(archivo);
    
    // Leer líneas
    int i = 0;
    while (fgets(buffer, sizeof(buffer), archivo) && i < lineas) {
        // Remover salto de línea
        buffer[strcspn(buffer, "\n")] = 0;
        resultado[i] = strdup(buffer);
        i++;
    }
    
    fclose(archivo);
    *total_lineas = lineas;
    return resultado;
}

instruccion_t parsear_instruccion(char* linea) {
    instruccion_t inst = {0};
    char* copia = strdup(linea);
    char* token = strtok(copia, " ");
    
    if (token == NULL) {
        inst.tipo = INST_UNKNOWN;
        free(copia);
        return inst;
    }
    
    // Determinar tipo de instrucción
    if (strcmp(token, "CREATE") == 0) {
        inst.tipo = INST_CREATE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "TRUNCATE") == 0) {
        inst.tipo = INST_TRUNCATE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.tamaño = atoi(token);
    }
    else if (strcmp(token, "WRITE") == 0) {
        inst.tipo = INST_WRITE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.direccion_base = atoi(token);
        token = strtok(NULL, " ");
        if (token) inst.contenido = strdup(token);
    }
    else if (strcmp(token, "READ") == 0) {
        inst.tipo = INST_READ;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.direccion_base = atoi(token);
        token = strtok(NULL, " ");
        if (token) inst.tamaño = atoi(token);
    }
    else if (strcmp(token, "TAG") == 0) {
        inst.tipo = INST_TAG;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
        token = strtok(NULL, " ");
        if (token) inst.file_tag_destino = strdup(token);
    }
    else if (strcmp(token, "COMMIT") == 0) {
        inst.tipo = INST_COMMIT;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "FLUSH") == 0) {
        inst.tipo = INST_FLUSH;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "DELETE") == 0) {
        inst.tipo = INST_DELETE;
        token = strtok(NULL, " ");
        if (token) inst.file_tag = strdup(token);
    }
    else if (strcmp(token, "END") == 0) {
        inst.tipo = INST_END;
    }
    else {
        inst.tipo = INST_UNKNOWN;
    }
    
    free(copia);
    return inst;
}

void ejecutar_instruccion(instruccion_t* inst, uint32_t query_id) {
    switch (inst->tipo) {
        case INST_CREATE:
            log_info(worker_logger, "Query %d: Ejecutando CREATE %s", query_id, inst->file_tag);
            // TODO: Comunicación con Storage
            break;
            
        case INST_TRUNCATE:
            log_info(worker_logger, "Query %d: Ejecutando TRUNCATE %s %d", 
                     query_id, inst->file_tag, inst->tamaño);
            // TODO: Comunicación con Storage
            break;
            
        case INST_WRITE:
            log_info(worker_logger, "Query %d: Ejecutando WRITE %s %d %s", 
                     query_id, inst->file_tag, inst->direccion_base, inst->contenido);
            // TODO: Memoria Interna + Storage
            break;
            
        case INST_READ:
            log_info(worker_logger, "Query %d: Ejecutando READ %s %d %d", 
                     query_id, inst->file_tag, inst->direccion_base, inst->tamaño);
            
            // Enviar mensaje de lectura al Master (simulado por ahora)
            char mensaje_lectura[512];
            snprintf(mensaje_lectura, sizeof(mensaje_lectura), 
                     "Archivo %s, contenido: DATOS_LEIDOS_DESDE_%d", 
                     inst->file_tag, inst->direccion_base);
            
            t_buffer* buffer_lectura = crear_buffer();
            add_uint32_to_buffer(buffer_lectura, query_id);
            add_string_to_buffer(buffer_lectura, mensaje_lectura);
            
            t_paquete* paquete_lectura = crear_paquete(MENSAJE_LECTURA, buffer_lectura);
            enviar_paquete(paquete_lectura, socket_master);
            
            free(buffer_lectura);
            free(paquete_lectura);
            break;
            
        case INST_TAG:
            log_info(worker_logger, "Query %d: Ejecutando TAG %s %s", 
                     query_id, inst->file_tag, inst->file_tag_destino);
            // TODO: Comunicación con Storage
            break;
            
        case INST_COMMIT:
            log_info(worker_logger, "Query %d: Ejecutando COMMIT %s", query_id, inst->file_tag);
            // TODO: Comunicación con Storage
            break;
            
        case INST_FLUSH:
            log_info(worker_logger, "Query %d: Ejecutando FLUSH %s", query_id, inst->file_tag);
            // TODO: Memoria Interna → Storage
            break;
            
        case INST_DELETE:
            log_info(worker_logger, "Query %d: Ejecutando DELETE %s", query_id, inst->file_tag);
            // TODO: Comunicación con Storage
            break;
            
        case INST_END:
            log_info(worker_logger, "Query %d: Ejecutando END - Finalizando query", query_id);
            break;
            
        default:
            log_warning(worker_logger, "Query %d: Instrucción desconocida", query_id);
            break;
    }
}

void liberar_instruccion(instruccion_t* inst) {
    if (inst->file_tag) free(inst->file_tag);
    if (inst->file_tag_destino) free(inst->file_tag_destino);
    if (inst->contenido) free(inst->contenido);
}