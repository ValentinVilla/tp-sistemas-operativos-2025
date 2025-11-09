#include "memoria_interna.h"

// GLOBALES
void* memoria_interna = NULL;
int cant_marcos = 0;
t_list* tabla_paginas;   // lista de entrada_pagina_t*
pthread_mutex_t mx_memoria;
int puntero_clock = 0;

// ======================
// Inicialización
// ======================
void memoria_inicializar() {
    memoria_interna = malloc(TAM_MEMORIA);
    cant_marcos = TAM_MEMORIA / BLOCK_SIZE;
    tabla_paginas = list_create();
    pthread_mutex_init(&mx_memoria, NULL);
    puntero_clock = 0;

    log_info(worker_logger, "Memoria interna inicializada: %d bytes, %d marcos de %d bytes",
             TAM_MEMORIA, cant_marcos, BLOCK_SIZE);
}

void memoria_destruir() {
    for (int i = 0; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* e = list_get(tabla_paginas, i);
        free(e->file_tag);
        free(e);
    }
    list_destroy(tabla_paginas);
    free(memoria_interna);
    pthread_mutex_destroy(&mx_memoria);
}

// ======================
// Helpers
// ======================
static uint64_t timestamp_now() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t) tv.tv_sec * 1000 + tv.tv_usec / 1000; // ms
}

// Busca entrada en tabla
static entrada_pagina_t* buscar_pagina(const char* file_tag, int num_pagina) {
    for (int i = 0; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* e = list_get(tabla_paginas, i);
        if (strcmp(e->file_tag, file_tag) == 0 && e->pagina == num_pagina) {
            return e;
        }
    }
    return NULL;
}

// ======================
// Algoritmos de Reemplazo
// ======================
static entrada_pagina_t* seleccionar_victima_LRU() {
    entrada_pagina_t* victima = list_get(tabla_paginas, 0);
    for (int i = 1; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* e = list_get(tabla_paginas, i);
        if (e->timestamp < victima->timestamp) {
            victima = e;
        }
    }
    return victima;
}

static entrada_pagina_t* seleccionar_victima_CLOCKM() {
    int total = list_size(tabla_paginas);
    entrada_pagina_t* candidato = NULL;
    int vueltas = 0;

    while (vueltas < 2) {
        entrada_pagina_t* e = list_get(tabla_paginas, puntero_clock);

        if (!e->uso && !e->modificado) {
            // Caso ideal: uso=0 y modificado=0, retornamos inmediatamente
            int victima_idx = puntero_clock;
            puntero_clock = (puntero_clock + 1) % total;
            return list_get(tabla_paginas, victima_idx);
        }

        if (!e->uso && e->modificado) {
            // Candidato posible (uso=0, modificado=1)
            // Guardar el primero que encontremos, pero seguir buscando
            if (candidato == NULL) {
                candidato = e;
            }
        }

        if (e->uso) {
            // Si uso=1, bajarlo a 0 y continuar
            e->uso = false;
        }

        // Avanzar el puntero
        puntero_clock = (puntero_clock + 1) % total;

        // Si completamos una vuelta completa
        if (puntero_clock == 0) {
            vueltas++;
            // Si ya tenemos un candidato (0,1) y dimos una vuelta, retornarlo
            if (candidato != NULL) {
                return candidato;
            }
        }
    }

    // Si después de 2 vueltas no encontramos nada (no debería pasar),
    // retornar el candidato o la primera página
    return candidato != NULL ? candidato : list_get(tabla_paginas, 0);
}

// Selección según config
static entrada_pagina_t* seleccionar_victima() {
    if (strcmp(ALGORITMO_REEMPLAZO, "LRU") == 0) {
        return seleccionar_victima_LRU();
    }
    return seleccionar_victima_CLOCKM();
}

// ======================
// Comunicación con Storage
// ======================
static bool enviar_pagina_storage(const char* file_tag, int num_pagina, void* origen) {
    // Parsear file_tag "MATERIAS:BASE" -> "MATERIAS" y "BASE"
    char* file_tag_copy = strdup(file_tag);
    char* nombreFile = strtok(file_tag_copy, ":");
    char* tagFile = strtok(NULL, ":");

    if (!nombreFile || !tagFile) {
        log_error(worker_logger, "Error: file_tag inválido '%s'", file_tag);
        free(file_tag_copy);
        return false;
    }

    // Crear buffer con: nombreFile, tagFile, num_bloque, contenido
    t_buffer* buffer = crear_buffer();
    add_string_to_buffer(buffer, nombreFile);
    add_string_to_buffer(buffer, tagFile);
    add_int_to_buffer(buffer, num_pagina);  // número de bloque lógico
    add_to_buffer(buffer, origen, BLOCK_SIZE);  // contenido del bloque

    // Enviar OP_WRITE_BLOCK al Storage
    t_paquete* paquete = crear_paquete(OP_WRITE_BLOCK, buffer);
    enviar_paquete(paquete, socket_storage);

    free(file_tag_copy);
    free(buffer);
    free(paquete);

    // Recibir confirmación del Storage
    op_code codigo;
    if (recv(socket_storage, &codigo, sizeof(op_code), MSG_WAITALL) <= 0) {
        log_error(worker_logger, "Error recibiendo respuesta de OP_WRITE_BLOCK");
        return false;
    }

    if (codigo != OP_WRITE_BLOCK) {
        log_error(worker_logger, "Respuesta inesperada del Storage: %d", codigo);
        return false;
    }

    // Recibir buffer de confirmación (puede estar vacío o con código de estado)
    t_buffer* buffer_resp = recv_buffer(socket_storage);
    if (buffer_resp) {
        free(buffer_resp->stream);
        free(buffer_resp);
    }

    return true;
}

static bool solicitar_pagina_storage(const char* file_tag, int num_pagina, void* destino) {
    // Parsear file_tag "MATERIAS:BASE" -> "MATERIAS" y "BASE"
    char* file_tag_copy = strdup(file_tag);
    char* nombreFile = strtok(file_tag_copy, ":");
    char* tagFile = strtok(NULL, ":");

    if (!nombreFile || !tagFile) {
        log_error(worker_logger, "Error: file_tag inválido '%s'", file_tag);
        free(file_tag_copy);
        return false;
    }

    // Crear buffer con: nombreFile, tagFile, num_bloque
    t_buffer* buffer = crear_buffer();
    add_string_to_buffer(buffer, nombreFile);
    add_string_to_buffer(buffer, tagFile);
    add_int_to_buffer(buffer, num_pagina);  // número de bloque lógico

    // Enviar OP_READ_BLOCK al Storage
    t_paquete* paquete = crear_paquete(OP_READ_BLOCK, buffer);
    enviar_paquete(paquete, socket_storage);

    free(file_tag_copy);
    free(buffer);
    free(paquete);

    // Recibir respuesta del Storage
    op_code codigo;
    if (recv(socket_storage, &codigo, sizeof(op_code), MSG_WAITALL) <= 0) {
        log_error(worker_logger, "Error recibiendo respuesta de OP_READ_BLOCK");
        return false;
    }

    if (codigo != OP_READ_BLOCK) {
        log_error(worker_logger, "Respuesta inesperada del Storage: %d", codigo);
        return false;
    }

    // Recibir el buffer con los datos del bloque
    t_buffer* buffer_resp = recv_buffer(socket_storage);
    if (!buffer_resp) {
        log_error(worker_logger, "Error al recibir datos del bloque");
        return false;
    }

    // Copiar los datos recibidos al destino (debe ser BLOCK_SIZE bytes)
    memcpy(destino, buffer_resp->stream, BLOCK_SIZE);

    free(buffer_resp->stream);
    free(buffer_resp);
    return true;
}

// ======================
// Manejo de páginas
// ======================
static entrada_pagina_t* cargar_pagina(const char* file_tag, int num_pagina, uint32_t query_id) {
    // Si hay lugar libre
    if (list_size(tabla_paginas) < cant_marcos) {
        entrada_pagina_t* nueva = malloc(sizeof(entrada_pagina_t));
        nueva->file_tag = strdup(file_tag);
        nueva->pagina = num_pagina;
        nueva->marco = list_size(tabla_paginas);
        nueva->modificado = false;
        nueva->uso = true;
        nueva->timestamp = timestamp_now();
        list_add(tabla_paginas, nueva);

        // Traer página desde Storage
        int marco_base = nueva->marco * BLOCK_SIZE;
        if (!solicitar_pagina_storage(file_tag, num_pagina, memoria_interna + marco_base)) {
            log_error(worker_logger, "Query %d: Error al traer página desde Storage", query_id);
            // En caso de error, la página queda con datos basura pero al menos está estructurada
        }

        // Parsear file_tag para los logs
        char* ft_copy_log = strdup(file_tag);
        char* nombre_log = strtok(ft_copy_log, ":");
        char* tag_log = strtok(NULL, ":");

        log_info(worker_logger, "Query %d: Se asigna el Marco: %d a la Página: %d perteneciente al - File: %s - Tag: %s",
                 query_id, nueva->marco, num_pagina, nombre_log ? nombre_log : "?", tag_log ? tag_log : "?");

        free(ft_copy_log);
        return nueva;
    }

    // Si no hay lugar, elegir víctima
    entrada_pagina_t* victima = seleccionar_victima();
    log_info(worker_logger, "## Query %d: Se reemplaza la página %s/%d por la %s/%d",
             query_id, victima->file_tag, victima->pagina, file_tag, num_pagina);

    if (victima->modificado) {
        // Enviar página modificada al Storage antes de reemplazarla
        int marco_base = victima->marco * BLOCK_SIZE;
        if (!enviar_pagina_storage(victima->file_tag, victima->pagina, memoria_interna + marco_base)) {
            log_error(worker_logger, "Query %d: Error al enviar página modificada al Storage", query_id);
            // Continuar de todos modos, los datos se pierden pero el sistema sigue
        }
        victima->modificado = false;
    }

    free(victima->file_tag);
    victima->file_tag = strdup(file_tag);
    victima->pagina = num_pagina;
    victima->uso = true;
    victima->timestamp = timestamp_now();

    // Traer la nueva página desde Storage
    int marco_base = victima->marco * BLOCK_SIZE;
    if (!solicitar_pagina_storage(file_tag, num_pagina, memoria_interna + marco_base)) {
        log_error(worker_logger, "Query %d: Error al traer página desde Storage después de reemplazo", query_id);
    }

    return victima;
}

// ======================
// Acceso
// ======================
void memoria_escribir(uint32_t query_id, const char* file_tag, int direccion, const char* valor) {
    int pagina = direccion / BLOCK_SIZE;
    int offset = direccion % BLOCK_SIZE;

    pthread_mutex_lock(&mx_memoria);

    entrada_pagina_t* entrada = buscar_pagina(file_tag, pagina);
    if (!entrada) {
        log_info(worker_logger, "Query %d: - Memoria Miss - File: %s - Pagina: %d",
                 query_id, file_tag, pagina);
    
        entrada = cargar_pagina(file_tag, pagina, query_id);
    }

    // Se aplica el retardo que dice el enunciado
    usleep(RETARDO_MEMORIA * 1000);

    // Escribir en memoria interna
    int marco_base = entrada->marco * BLOCK_SIZE;
    memcpy(memoria_interna + marco_base + offset, valor, strlen(valor));

    entrada->modificado = true;
    entrada->uso = true;
    entrada->timestamp = timestamp_now();

    log_info(worker_logger, "Query %d: Acción: ESCRIBIR - Dirección Física: %d - Valor: %s",
             query_id, marco_base + offset, valor);

    pthread_mutex_unlock(&mx_memoria);
}

char* memoria_leer(uint32_t query_id, const char* file_tag, int direccion, int tamanio) {
    int pagina = direccion / BLOCK_SIZE;
    int offset = direccion % BLOCK_SIZE;

    pthread_mutex_lock(&mx_memoria);

    entrada_pagina_t* entrada = buscar_pagina(file_tag, pagina);
    if (!entrada) {
        log_info(worker_logger, "Query %d: - Memoria Miss - File: %s - Pagina: %d",
                 query_id, file_tag, pagina);
                 
        entrada = cargar_pagina(file_tag, pagina, query_id);
    }

    // Se aplica el retardo que dice el enunciado
    usleep(RETARDO_MEMORIA * 1000);

    int marco_base = entrada->marco * BLOCK_SIZE;
    char* buffer = malloc(tamanio + 1);
    memcpy(buffer, memoria_interna + marco_base + offset, tamanio);
    buffer[tamanio] = '\0';

    entrada->uso = true;
    entrada->timestamp = timestamp_now();

    log_info(worker_logger, "Query %d: Acción: LEER - Dirección Física: %d - Valor: %s",
             query_id, marco_base + offset, buffer);

    pthread_mutex_unlock(&mx_memoria);
    return buffer;
}

// ======================
// Mantenimiento
// ======================
void flush_file(const char* file_tag, uint32_t query_id) {
    pthread_mutex_lock(&mx_memoria);

    for (int i = 0; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* entrada = list_get(tabla_paginas, i);
        if (strcmp(entrada->file_tag, file_tag) == 0 && entrada->modificado) {
            log_info(worker_logger, "Query %d: FLUSH pagina %d del File %s",
                     query_id, entrada->pagina, entrada->file_tag);

            // Enviar página modificada al Storage
            int marco_base = entrada->marco * BLOCK_SIZE;
            if (!enviar_pagina_storage(entrada->file_tag, entrada->pagina, memoria_interna + marco_base)) {
                log_error(worker_logger, "Query %d: Error al hacer flush de página al Storage", query_id);
                // Continuar con las demás páginas aunque esta falle
            } else {
                // Solo marcar como no modificada si el envío fue exitoso
                entrada->modificado = false;
            }
        }
    }

    pthread_mutex_unlock(&mx_memoria);
}

void flush_todas_las_paginas(uint32_t query_id) {
    pthread_mutex_lock(&mx_memoria);

    log_info(worker_logger, "Query %d: Haciendo flush de TODAS las páginas modificadas antes de desalojo", query_id);

    for (int i = 0; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* entrada = list_get(tabla_paginas, i);
        if (entrada->modificado) {
            log_info(worker_logger, "Query %d: FLUSH pagina %d del File %s",
                     query_id, entrada->pagina, entrada->file_tag);

            // Enviar página modificada al Storage
            int marco_base = entrada->marco * BLOCK_SIZE;
            if (!enviar_pagina_storage(entrada->file_tag, entrada->pagina, memoria_interna + marco_base)) {
                log_error(worker_logger, "Query %d: Error al hacer flush de página al Storage", query_id);
                // Continuar con las demás páginas aunque esta falle
            } else {
                // Solo marcar como no modificada si el envío fue exitoso
                entrada->modificado = false;
            }
        }
    }

    pthread_mutex_unlock(&mx_memoria);
}

void liberar_paginas_file(const char* file_tag, uint32_t query_id) {
    pthread_mutex_lock(&mx_memoria);

    for (int i = 0; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* entrada = list_get(tabla_paginas, i);
        if (strcmp(entrada->file_tag, file_tag) == 0) {
            // Parsear file_tag para el log
            char* ft_copy = strdup(entrada->file_tag);
            char* nombre = strtok(ft_copy, ":");
            char* tag = strtok(NULL, ":");

            log_info(worker_logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s",
                     query_id, entrada->marco, nombre ? nombre : "?", tag ? tag : "?");

            free(ft_copy);
            list_remove(tabla_paginas, i);
            free(entrada->file_tag);
            free(entrada);
            i--;
        }
    }

    pthread_mutex_unlock(&mx_memoria);
}
