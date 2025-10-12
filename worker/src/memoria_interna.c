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
    while (1) {
        entrada_pagina_t* e = list_get(tabla_paginas, puntero_clock);

        if (!e->uso && !e->modificado) {
            // caso ideal: uso=0 y modificado=0
            return e;
        }

        if (!e->uso && e->modificado) {
            // candidato posible, pero si no encuentro otro lo elijo después
            entrada_pagina_t* candidato = e;
            puntero_clock = (puntero_clock + 1) % total;
            return candidato;
        }

        // si uso=1, lo bajo a 0 y sigo
        e->uso = false;
        puntero_clock = (puntero_clock + 1) % total;
    }
}

// Selección según config
static entrada_pagina_t* seleccionar_victima() {
    if (strcmp(ALGORITMO_REEMPLAZO, "LRU") == 0) {
        return seleccionar_victima_LRU();
    }
    return seleccionar_victima_CLOCKM();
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

        log_info(worker_logger, "Query %d: - Memoria Add - File: %s - Pagina: %d - Marco: %d",
                 query_id, file_tag, num_pagina, nueva->marco);
        return nueva;
    }

    // Si no hay lugar, elegir víctima
    entrada_pagina_t* victima = seleccionar_victima();
    log_info(worker_logger, "## Query %d: Se reemplaza la página %s/%d por la %s/%d",
             query_id, victima->file_tag, victima->pagina, file_tag, num_pagina);

    if (victima->modificado) {
        // TODO: enviar al Storage
        int marco_base = victima->marco * BLOCK_SIZE;
        //storage_flush(victima->file_tag, victima->pagina, memoria_interna + marco_base, BLOCK_SIZE); TODO hacer esto en otro archivo en plan storadge_api.c
        victima->modificado = false;
    }

    free(victima->file_tag);
    victima->file_tag = strdup(file_tag);
    victima->pagina = num_pagina;
    victima->uso = true;
    victima->timestamp = timestamp_now();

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
            // TODO: enviar a Storage
            entrada->modificado = false;
        }
    }

    pthread_mutex_unlock(&mx_memoria);
}

void liberar_paginas_file(const char* file_tag, uint32_t query_id) {
    pthread_mutex_lock(&mx_memoria);

    for (int i = 0; i < list_size(tabla_paginas); i++) {
        entrada_pagina_t* entrada = list_get(tabla_paginas, i);
        if (strcmp(entrada->file_tag, file_tag) == 0) {
            log_info(worker_logger, "Query %d: Se libera el Marco %d perteneciente al File %s",
                     query_id, entrada->marco, entrada->file_tag);
            list_remove(tabla_paginas, i);
            free(entrada->file_tag);
            free(entrada);
            i--;
        }
    }

    pthread_mutex_unlock(&mx_memoria);
}
