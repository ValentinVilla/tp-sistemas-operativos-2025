#include "gestor_worker.h"

// VARIABLES GLOBALES
t_log *worker_logger;
t_config *worker_config;
int socket_master;           // Socket para EJECUTAR_QUERY (dispatch)
int socket_master_interrupt; // Socket para interrupciones (DESALOJAR_QUERY, AVISO_FINALIZACION)
int socket_storage;

// CONFIG MASTER
char *IP_MASTER;
char *PUERTO_MASTER;
char *LOG_LEVEL;
char *PATH_QUERIES;

// CONFIG STORAGE
char *IP_STORAGE;
char *PUERTO_STORAGE;
int BLOCK_SIZE = 0;

// CONFIG WORKER
int TAM_MEMORIA;
int RETARDO_MEMORIA;
char *ALGORITMO_REEMPLAZO;

// PARAMETROS DE EJECUCION
char *archivo_config;
int worker_id;

// ESTADO DE EJECUCION
bool ejecutando_query = false;
uint32_t query_actual_id = 0;
int pc_actual = 0;
pthread_mutex_t mx_ejecucion;

void procesar_argumentos(int argc, char *argv[])
{
    if (argc < 3)
    {
        printf("Uso: %s [archivo_config] [worker_id]\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    archivo_config = argv[1];
    worker_id = atoi(argv[2]);
}

// =========================
// CONEXIONES
// =========================
void conectar_al_storage()
{
    socket_storage = crear_conexion(worker_logger, "Worker", IP_STORAGE, PUERTO_STORAGE);

    if (socket_storage == -1)
    {
        log_error(worker_logger, "Error al conectar con el Storage");
        exit(EXIT_FAILURE);
    }

    // Enviar handshake al Storage
    t_buffer *buffer = crear_buffer();
    add_int_to_buffer(buffer, worker_id);

    t_paquete *paquete = crear_paquete(HANDSHAKE_WORKER, buffer);
    enviar_paquete(paquete, socket_storage);

    // Recibo el paquete de respuesta del storage y hago validaciones
    op_code codigo;
    if (recv(socket_storage, &codigo, sizeof(op_code), MSG_WAITALL) <= 0)
    {
        log_error(worker_logger, "Error recibiendo op_code del Storage");
        close(socket_storage);
        exit(EXIT_FAILURE);
    }

    if (codigo != HANDSHAKE_WORKER)
    {
        log_error(worker_logger, "Mensaje inesperado en handshake con Storage: %d", codigo);
        close(socket_storage);
        exit(EXIT_FAILURE);
    }

    t_buffer *buffer_resp = recv_buffer(socket_storage);
    if (!buffer_resp)
    {
        log_error(worker_logger, "Error al recibir handshake de Storage");
        exit(EXIT_FAILURE);
    }

    BLOCK_SIZE = extraer_int_de_buffer(buffer_resp);

    log_info(worker_logger, "Conexión al Storage exitosa. Block Size = %d", BLOCK_SIZE);

    free(buffer);
    free(paquete);
    free(buffer_resp);
}

void finalizar_query_con_error(uint32_t query_id, const char *mensaje_error)
{
    log_error(worker_logger, "Query %d: Finalizando con ERROR - %s", query_id, mensaje_error);

    t_buffer *buffer_error = crear_buffer();
    add_uint32_to_buffer(buffer_error, query_id);
    add_string_to_buffer(buffer_error, (char *)mensaje_error);

    t_paquete *paquete_error = crear_paquete(QUERY_TERMINADA, buffer_error);
    enviar_paquete(paquete_error, socket_master);

    free(buffer_error);
    free(paquete_error);

    // Marcar como no ejecutando para detener el loop
    pthread_mutex_lock(&mx_ejecucion);
    ejecutando_query = false;
    pthread_mutex_unlock(&mx_ejecucion);
}

bool recibir_respuesta_storage(uint32_t query_id, op_code operacion_esperada, char **out_error_msg)
{
    op_code codigo_resp;
    if (recv(socket_storage, &codigo_resp, sizeof(op_code), MSG_WAITALL) <= 0)
    {
        log_error(worker_logger, "Query %d: Error recibiendo op_code de respuesta del Storage", query_id);
        if (out_error_msg)
            *out_error_msg = strdup("Error recibiendo respuesta del Storage");
        return false;
    }

    if (codigo_resp != operacion_esperada)
    {
        log_error(worker_logger, "Query %d: Respuesta inesperada del Storage. Esperaba %d, recibió %d",
                  query_id, operacion_esperada, codigo_resp);
        if (out_error_msg)
            *out_error_msg = strdup("Respuesta inesperada del Storage");
        return false;
    }

    t_buffer *buffer_resp = recv_buffer(socket_storage);
    if (!buffer_resp)
    {
        log_error(worker_logger, "Query %d: Error al recibir buffer de respuesta del Storage", query_id);
        if (out_error_msg)
            *out_error_msg = strdup("Error al recibir buffer de respuesta del Storage");
        return false;
    }

    int resultado = extraer_int_de_buffer(buffer_resp);

    // Extraer mensaje de error si existe (el buffer tiene más datos después del int)
    char *mensaje_error = NULL;
    if (resultado != 0 && buffer_resp->size > 0)
    {
        mensaje_error = extraer_string_de_buffer(buffer_resp);
    }

    free(buffer_resp);

    if (resultado != 0)
    {
        if (mensaje_error && strlen(mensaje_error) > 0)
        {
            log_error(worker_logger, "Query %d: Operación falló en Storage - %s", query_id, mensaje_error);

            // Propagar el mensaje de error del Storage
            if (out_error_msg)
                *out_error_msg = strdup(mensaje_error);
        }
        else
        {
            log_error(worker_logger, "Query %d: Operación falló en Storage. Código de error: %d", query_id, resultado);

            if (out_error_msg)
            {
                char temp[256];
                snprintf(temp, sizeof(temp), "Operación falló en Storage (código %d)", resultado);
                *out_error_msg = strdup(temp);
            }
        }

        if (mensaje_error)
            free(mensaje_error);
        return false;
    }

    return true;
}

void conectar_al_master()
{
    socket_master = crear_conexion(worker_logger, "Worker", IP_MASTER, PUERTO_MASTER);

    if (socket_master == -1)
    {
        log_error(worker_logger, "Error al conectar con el Master (dispatch)");
        exit(EXIT_FAILURE);
    }

    // Enviar HANDSHAKE_WORKER_DISPATCH
    t_buffer *buffer = crear_buffer();
    add_string_to_buffer(buffer, archivo_config);
    add_int_to_buffer(buffer, worker_id);

    t_paquete *paquete = crear_paquete(HANDSHAKE_WORKER_DISPATCH, buffer);
    enviar_paquete(paquete, socket_master);

    log_info(worker_logger, "Conexión DISPATCH al Master exitosa. Worker ID: %d", worker_id);

    free(buffer);
    free(paquete);
}

void conectar_al_master_interrupt()
{
    socket_master_interrupt = crear_conexion(worker_logger, "Worker", IP_MASTER, PUERTO_MASTER);

    if (socket_master_interrupt == -1)
    {
        log_error(worker_logger, "Error al conectar con el Master (interrupt)");
        exit(EXIT_FAILURE);
    }

    // Enviar HANDSHAKE_WORKER_INTERRUPT
    t_buffer *buffer = crear_buffer();
    add_string_to_buffer(buffer, archivo_config);
    add_int_to_buffer(buffer, worker_id);

    t_paquete *paquete = crear_paquete(HANDSHAKE_WORKER_INTERRUPT, buffer);
    enviar_paquete(paquete, socket_master_interrupt);

    log_info(worker_logger, "Conexión INTERRUPT al Master exitosa. Worker ID: %d", worker_id);

    free(buffer);
    free(paquete);
}
// Wrapper para crear el hilo de interrupciones
void *hilo_procesar_interrupciones_master(void *arg)
{
    procesar_interrupciones_master();
    return NULL;
}

// Hilo que escucha SOLO interrupciones en socket_master_interrupt
void procesar_interrupciones_master()
{
    op_code mensaje;

    while (1)
    {
        if (recv(socket_master_interrupt, &mensaje, sizeof(op_code), 0) <= 0)
        {
            log_error(worker_logger, "Conexión INTERRUPT con Master perdida");
            break;
        }

        switch (mensaje)
        {
        case DESALOJAR_QUERY:
        {
            t_buffer *buffer = recv_buffer(socket_master_interrupt);

            if (!buffer)
            {
                log_error(worker_logger, "Error al recibir buffer DESALOJAR_QUERY");
                break;
            }

            uint32_t query_id = extraer_uint32_de_buffer(buffer);

            pthread_mutex_lock(&mx_ejecucion);

            if (ejecutando_query && query_actual_id == query_id)
            {
                log_info(worker_logger, "## Query <%d>: Desalojada por pedido del Master", query_id);

                // Marcar como no ejecutando para que ejecutar_query() se detenga
                ejecutando_query = false;

                pthread_mutex_unlock(&mx_ejecucion);

                // IMPORTANTE: Hacer FLUSH de todas las páginas modificadas antes de desalojar
                // Esto es requerido por el enunciado
                flush_todas_las_paginas(query_id);

                pthread_mutex_lock(&mx_ejecucion);

                // Respondemos con PC actual por el MISMO socket de interrupciones
                t_buffer *buffer_respuesta = crear_buffer();
                add_int_to_buffer(buffer_respuesta, pc_actual + 1);

                t_paquete *paquete_respuesta = crear_paquete(RESPUESTA_DESALOJO, buffer_respuesta);
                enviar_paquete(paquete_respuesta, socket_master_interrupt);

                free(buffer_respuesta);
                free(paquete_respuesta);
            }

            pthread_mutex_unlock(&mx_ejecucion);

            free(buffer);
            break;
        }

        case AVISO_FINALIZACION:
        {
            t_buffer *buffer = recv_buffer(socket_master_interrupt);

            uint32_t query_id = extraer_int_de_buffer(buffer);

            pthread_mutex_lock(&mx_ejecucion);

            if (ejecutando_query && query_actual_id == query_id)
            {
                log_info(worker_logger, "Query %d: Cancelada por Master", query_id);
                ejecutando_query = false;
            }

            pthread_mutex_unlock(&mx_ejecucion);

            free(buffer);
            break;
        }

        default:
            log_warning(worker_logger, "Mensaje inesperado en socket INTERRUPT: %d", mensaje);
            break;
        }
    }
}

// Hilo principal: escucha SOLO EJECUTAR_QUERY en socket_master
void procesar_mensajes_master()
{
    op_code mensaje;

    while (1)
    {
        if (recv(socket_master, &mensaje, sizeof(op_code), 0) <= 0)
        {
            log_error(worker_logger, "Conexión DISPATCH con Master perdida");
            break;
        }

        switch (mensaje)
        {
        case EJECUTAR_QUERY:
        {
            t_buffer *buffer = recv_buffer(socket_master);

            if (!buffer)
            {
                log_error(worker_logger, "Error al recibir buffer EJECUTAR_QUERY");
                break;
            }

            uint32_t query_id = extraer_int_de_buffer(buffer);
            char *path_query = extraer_string_de_buffer(buffer);
            int pc_inicial = extraer_int_de_buffer(buffer);

            log_info(worker_logger, "## Query <%d>: Se recibe la Query. El path de operaciones es: <%s>",
                     query_id, path_query);

            // Crear estructura para pasar datos
            datos_query_t *datos = malloc(sizeof(datos_query_t));
            datos->query_id = query_id;
            datos->path_query = strdup(path_query);
            datos->pc_inicial = pc_inicial;

            // Ejecutar bloqueantemente
            // Mientras se ejecuta, el hilo de interrupciones puede recibir DESALOJAR_QUERY
            // y cambiar ejecutando_query a false
            ejecutar_query(datos);

            free(path_query);
            free(buffer);
            break;
        }

        default:
            log_warning(worker_logger, "Mensaje inesperado en socket DISPATCH: %d (solo se esperaba EJECUTAR_QUERY)", mensaje);
            break;
        }
    }
}

// ===== FUNCIONES DE EJECUCION DE QUERIES =====

void ejecutar_query(void *arg)
{
    datos_query_t *datos = (datos_query_t *)arg;
    uint32_t query_id = datos->query_id;
    char *path_query = datos->path_query;
    int pc_inicial = datos->pc_inicial;

    pthread_mutex_lock(&mx_ejecucion);
    ejecutando_query = true;
    query_actual_id = query_id;
    pc_actual = pc_inicial;
    pthread_mutex_unlock(&mx_ejecucion);

    // Cargar archivo .query
    int total_lineas;
    char **lineas = cargar_archivo_query(PATH_QUERIES, path_query, &total_lineas); // char** es como un vector

    if (lineas == NULL)
    {
        log_error(worker_logger, "Query %d: Error al cargar archivo %s", query_id, path_query);
        goto cleanup;
    }

    log_info(worker_logger, "Query %d: Iniciando ejecución desde PC %d", query_id, pc_inicial);

    // Ejecutar desde PC inicial hasta END o desalojo
    bool sigue_ejecutando = true;

    for (int i = pc_inicial; i < total_lineas && sigue_ejecutando; i++)
    {
        pthread_mutex_lock(&mx_ejecucion);
        pc_actual = i;
        pthread_mutex_unlock(&mx_ejecucion);

        // FETCH de la instrucción
        log_info(worker_logger, "## Query <%d>: FETCH - Program Counter: <%d> - <%s>",
                 query_id, i, lineas[i]);

        // Parsear y ejecutar instrucción
        instruccion_t inst = parsear_instruccion(lineas[i]);

        if (inst.tipo == INST_UNKNOWN)
        {
            log_error(worker_logger, "Query %d: Instrucción desconocida en PC %d: %s",
                      query_id, i, lineas[i]);
            continue;
        }

        // Ejecutar instrucción
        ejecutar_instruccion(&inst, query_id);

        // Verificar si la query sigue ejecutando (puede haber sido cancelada por error)
        pthread_mutex_lock(&mx_ejecucion);
        if (!ejecutando_query)
        {
            pthread_mutex_unlock(&mx_ejecucion);
            liberar_instruccion(&inst);
            sigue_ejecutando = false;
            break;
        }
        pthread_mutex_unlock(&mx_ejecucion);

        log_info(worker_logger, "## Query <%d>: - Instrucción realizada: <%s>",
                 query_id, lineas[i]);

        // Si es END, terminar ejecución
        if (inst.tipo == INST_END)
        {
            liberar_instruccion(&inst);
            break;
        }

        liberar_instruccion(&inst);

        // Verificar desalojo DESPUÉS de ejecutar
        pthread_mutex_lock(&mx_ejecucion);
        if (!ejecutando_query)
        {
            pthread_mutex_unlock(&mx_ejecucion);
            log_info(worker_logger, "Query %d: Ejecución interrumpida después de PC %d", query_id, i);
            sigue_ejecutando = false;
            break;
        }
        pthread_mutex_unlock(&mx_ejecucion);

        // Simular retardo de ejecución (1 segundo por instrucción)
        // sleep(1);  // Comentado para permitir desalojo inmediato
    }

    // Si llegamos aquí, verificar si terminó exitosamente o fue desalojada
    pthread_mutex_lock(&mx_ejecucion);
    if (ejecutando_query && sigue_ejecutando)
    {
        ejecutando_query = false;

        // Enviar finalización al Master
        char resultado[100];
        sprintf(resultado, "Query %d ejecutada exitosamente con %d instrucciones",
                query_id, total_lineas);

        t_buffer *buffer_resultado = crear_buffer();
        add_uint32_to_buffer(buffer_resultado, query_id);
        add_string_to_buffer(buffer_resultado, resultado);

        t_paquete *paquete_resultado = crear_paquete(QUERY_TERMINADA, buffer_resultado);
        enviar_paquete(paquete_resultado, socket_master);

        log_info(worker_logger, "Query %d: Finalizada exitosamente", query_id);

        free(buffer_resultado);
        free(paquete_resultado);
    }
    pthread_mutex_unlock(&mx_ejecucion);

cleanup:
    // Liberar memoria de líneas
    for (int i = 0; i < total_lineas; i++)
    {
        free(lineas[i]);
    }
    free(lineas);

    free(datos->path_query);
    free(datos);
}

void ejecutar_instruccion(instruccion_t *inst, uint32_t query_id)
{
    switch (inst->tipo)
    {
    case INST_CREATE:
    {
        t_buffer *buffer = crear_buffer();
        // sea inst->file_tag es el nombre del archivo a crear y el  tag => MATERIAS:BASE
        char *file_tag_copy = strdup(inst->file_tag);  // Hacer copia para no modificar el original
        char *nombreFile = strtok(file_tag_copy, ":"); // esto lo que ahce es separar el string en dos partes
        char *tagFile = strtok(NULL, ":");

        add_uint32_to_buffer(buffer, query_id);
        add_string_to_buffer(buffer, nombreFile);
        add_string_to_buffer(buffer, tagFile);

        t_paquete *paquete = crear_paquete(OP_CREATE_FILE, buffer);

        enviar_paquete(paquete, socket_storage);

        char *error_storage = NULL;
        if (!recibir_respuesta_storage(query_id, OP_CREATE_FILE, &error_storage))
        {
            char mensaje_error[512];
            if (error_storage && strlen(error_storage) > 0)
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación CREATE para %s - %s", inst->file_tag, error_storage);
            }
            else
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación CREATE para %s", inst->file_tag);
            }

            if (error_storage)
                free(error_storage);

            finalizar_query_con_error(query_id, mensaje_error);

            free(file_tag_copy);
            free(buffer);
            free(paquete);
            break;
        }

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <CREATE>", query_id);

        free(file_tag_copy);
        free(buffer);
        free(paquete);

        break;
    }

    case INST_TRUNCATE:
    {
        t_buffer *buffer_truncate = crear_buffer();

        char *file_tag_copy_trunc = strdup(inst->file_tag); // Hacer copia
        char *nombreFile_trunc = strtok(file_tag_copy_trunc, ":");
        char *tagFile_trunc = strtok(NULL, ":");

        add_uint32_to_buffer(buffer_truncate, query_id);
        add_string_to_buffer(buffer_truncate, nombreFile_trunc);
        add_string_to_buffer(buffer_truncate, tagFile_trunc);
        add_int_to_buffer(buffer_truncate, inst->tamanio);

        t_paquete *paquete_truncate = crear_paquete(OP_TRUNCATE_FILE, buffer_truncate);
        enviar_paquete(paquete_truncate, socket_storage);

        char *error_truncate = NULL;
        if (!recibir_respuesta_storage(query_id, OP_TRUNCATE_FILE, &error_truncate))
        {
            char mensaje_error[512];
            if (error_truncate && strlen(error_truncate) > 0)
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación TRUNCATE para %s - %s", inst->file_tag, error_truncate);
            }
            else
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación TRUNCATE para %s", inst->file_tag);
            }

            if (error_truncate)
                free(error_truncate);

            finalizar_query_con_error(query_id, mensaje_error);

            free(file_tag_copy_trunc);
            free(buffer_truncate);
            free(paquete_truncate);
            break;
        }

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <TRUNCATE>", query_id);

        free(file_tag_copy_trunc);
        free(buffer_truncate);
        free(paquete_truncate);
        break;
    }
    case INST_WRITE:
    {
        bool exito = memoria_escribir(query_id, inst->file_tag, inst->direccion_base, inst->contenido);

        if (!exito)
        {
            char mensaje_error[256];
            snprintf(mensaje_error, sizeof(mensaje_error),
                     "Error en operación WRITE para %s", inst->file_tag);
            finalizar_query_con_error(query_id, mensaje_error);
            break;
        }

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <WRITE>", query_id);
        break;
    }

    case INST_READ:
    {
        char *contenido_leido = memoria_leer(query_id, inst->file_tag, inst->direccion_base, inst->tamanio);

        if (!contenido_leido)
        {
            char mensaje_error[256];
            snprintf(mensaje_error, sizeof(mensaje_error),
                     "Error en operación READ para %s", inst->file_tag);
            finalizar_query_con_error(query_id, mensaje_error);
            break;
        }

        // Enviar al Master
        t_buffer *buffer_lectura = crear_buffer();
        add_uint32_to_buffer(buffer_lectura, query_id);
        add_string_to_buffer(buffer_lectura, inst->file_tag);
        add_string_to_buffer(buffer_lectura, contenido_leido);

        t_paquete *paquete_lectura = crear_paquete(MENSAJE_LECTURA, buffer_lectura);
        enviar_paquete(paquete_lectura, socket_master);

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <READ>", query_id);

        free(contenido_leido);
        free(buffer_lectura->stream);
        free(buffer_lectura);
        free(paquete_lectura);
        break;
    }

    case INST_TAG:
    {
        t_buffer *buffer_tag = crear_buffer();

        // Hacer copias para no modificar los originales
        char *file_tag_copy_origen = strdup(inst->file_tag);
        char *file_tag_copy_destino = strdup(inst->file_tag_destino);

        char *nombreFile_origen = strtok(file_tag_copy_origen, ":");
        char *tagFile_origen = strtok(NULL, ":");

        char *nombreFile_destino = strtok(file_tag_copy_destino, ":");
        char *tagFile_destino = strtok(NULL, ":");

        // Validar que el File origen y destino sean el mismo
        if (strcmp(nombreFile_origen, nombreFile_destino) != 0)
        {
            char mensaje_error[256];
            snprintf(mensaje_error, sizeof(mensaje_error),
                     "Error en TAG: No se puede copiar entre Files diferentes (%s -> %s)",
                     nombreFile_origen, nombreFile_destino);
            log_error(worker_logger, "Query %d: %s", query_id, mensaje_error);
            finalizar_query_con_error(query_id, mensaje_error);

            free(file_tag_copy_origen);
            free(file_tag_copy_destino);
            break;
        }

        add_uint32_to_buffer(buffer_tag, query_id);
        add_string_to_buffer(buffer_tag, nombreFile_origen);
        add_string_to_buffer(buffer_tag, tagFile_origen);
        add_string_to_buffer(buffer_tag, tagFile_destino);

        t_paquete *paquete_tag = crear_paquete(OP_TAG_FILE, buffer_tag);
        enviar_paquete(paquete_tag, socket_storage);

        // Esperar respuesta del Storage
        char *error_tag = NULL;
        if (!recibir_respuesta_storage(query_id, OP_TAG_FILE, &error_tag))
        {
            char mensaje_error[512];
            if (error_tag && strlen(error_tag) > 0)
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación TAG de %s a %s - %s",
                         inst->file_tag, inst->file_tag_destino, error_tag);
            }
            else
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación TAG de %s a %s",
                         inst->file_tag, inst->file_tag_destino);
            }

            if (error_tag)
                free(error_tag);

            finalizar_query_con_error(query_id, mensaje_error);

            free(file_tag_copy_origen);
            free(file_tag_copy_destino);
            free(buffer_tag);
            free(paquete_tag);
            break;
        }

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <TAG>", query_id);
        free(file_tag_copy_origen);
        free(file_tag_copy_destino);
        free(buffer_tag);
        free(paquete_tag);
        break;
    }
    case INST_COMMIT:
    {
        // Hacer flush de las paginas modificadas antes de hacer commit
        flush_file(inst->file_tag, query_id, NULL);

        t_buffer *buffer_commit = crear_buffer();
        char *file_tag_copy_commit = strdup(inst->file_tag);
        char *nombreFile_commit = strtok(file_tag_copy_commit, ":");
        char *tagFile_commit = strtok(NULL, ":");

        add_uint32_to_buffer(buffer_commit, query_id);
        add_string_to_buffer(buffer_commit, nombreFile_commit);
        add_string_to_buffer(buffer_commit, tagFile_commit);

        t_paquete *paquete_commit = crear_paquete(OP_COMMIT_TAG, buffer_commit);
        enviar_paquete(paquete_commit, socket_storage);

        char *error_commit = NULL;
        if (!recibir_respuesta_storage(query_id, OP_COMMIT_TAG, &error_commit))
        {
            char mensaje_error[512];
            if (error_commit && strlen(error_commit) > 0)
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operacion COMMIT para %s - %s", inst->file_tag, error_commit);
            }
            else
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operacion COMMIT para %s", inst->file_tag);
            }

            if (error_commit)
                free(error_commit);

            finalizar_query_con_error(query_id, mensaje_error);

            free(file_tag_copy_commit);
            free(buffer_commit);
            free(paquete_commit);
            break;
        }

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <COMMIT>", query_id);

        // Liberar paginas de memoria interna despurs del commit exitoso
        liberar_paginas_file(inst->file_tag, query_id);

        free(file_tag_copy_commit);
        free(buffer_commit);
        free(paquete_commit);
        break;
    }

    case INST_FLUSH:
    {
        // Flush todas las páginas modificadas del archivo
        char *error_msg = NULL;
        bool exito = flush_file(inst->file_tag, query_id, &error_msg);

        if (!exito)
        {
            char mensaje_error[512];
            if (error_msg && strlen(error_msg) > 0)
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación FLUSH para %s - %s", inst->file_tag, error_msg);
            }
            else
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación FLUSH para %s", inst->file_tag);
            }

            if (error_msg)
                free(error_msg);

            finalizar_query_con_error(query_id, mensaje_error);
            break;
        }

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <FLUSH>", query_id);
        break;
    }

    case INST_DELETE:
    {
        char *file_tag_copy = strdup(inst->file_tag);
        char *nombreFile = strtok(file_tag_copy, ":");
        char *tagFile = strtok(NULL, ":");

        if (!nombreFile || !tagFile)
        {
            log_error(worker_logger, "Query %d: file_tag inválido '%s' en DELETE",
                      query_id, inst->file_tag);
            char mensaje_error[256];
            snprintf(mensaje_error, sizeof(mensaje_error),
                     "Error en DELETE: file_tag inválido '%s'", inst->file_tag);
            finalizar_query_con_error(query_id, mensaje_error);
            free(file_tag_copy);
            break;
        }

        t_buffer *buffer_delete = crear_buffer();
        add_uint32_to_buffer(buffer_delete, query_id);
        add_string_to_buffer(buffer_delete, nombreFile);
        add_string_to_buffer(buffer_delete, tagFile);

        t_paquete *paquete_delete = crear_paquete(OP_DELETE_TAG, buffer_delete);
        enviar_paquete(paquete_delete, socket_storage);

        char *error_delete = NULL;
        if (!recibir_respuesta_storage(query_id, OP_DELETE_TAG, &error_delete))
        {
            char mensaje_error[512];
            if (error_delete && strlen(error_delete) > 0)
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación DELETE para %s - %s", inst->file_tag, error_delete);
            }
            else
            {
                snprintf(mensaje_error, sizeof(mensaje_error),
                         "Error en operación DELETE para %s", inst->file_tag);
            }

            if (error_delete)
                free(error_delete);

            finalizar_query_con_error(query_id, mensaje_error);
            free(file_tag_copy);
            free(buffer_delete);
            free(paquete_delete);
            break;
        }

        // Liberar páginas de memoria interna del tag eliminado
        liberar_paginas_file(inst->file_tag, query_id);

        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <DELETE>", query_id);
        log_info(worker_logger, "## Query <%d>: - Instrucción realizada: <DELETE %s>",
                 query_id, inst->file_tag);

        free(file_tag_copy);
        free(buffer_delete);
        free(paquete_delete);
        break;
    }

    case INST_END:
        // TODO HACERLO
        log_info(worker_logger, "## Query <%d>: Instrucción realizada: <END>", query_id);
        break;

    default:
        log_warning(worker_logger, "Query %d: Instrucción desconocida", query_id);
        break;
    }
}