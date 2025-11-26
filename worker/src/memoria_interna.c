#include "memoria_interna.h"

// GLOBALES
void *memoria_interna = NULL;
int cant_marcos = 0;
pthread_mutex_t mx_memoria;
t_list *lista_archivos;
pagina_t **vector_de_marcos;
int puntero_clock = 0;

// ======================
// Inicialización
// ======================
void memoria_inicializar()
{
    memoria_interna = malloc(TAM_MEMORIA);
    if (!memoria_interna)
    {
        log_error(worker_logger, "Fallo malloc de memoria interna");
        exit(EXIT_FAILURE);
    }

    cant_marcos = TAM_MEMORIA / BLOCK_SIZE;

    lista_archivos = list_create();
    vector_de_marcos = calloc(cant_marcos, sizeof(pagina_t *)); // apunta a la pagina que esta ocupando el marco[i]

    pthread_mutex_init(&mx_memoria, NULL);
    puntero_clock = 0;

    log_info(worker_logger, "Memoria interna inicializada: %d bytes, %d marcos. Esquema: Tabla por Archivo.",
             TAM_MEMORIA, cant_marcos);
}

void memoria_destruir()
{
    free(memoria_interna);
    free(vector_de_marcos);

    for (int i = 0; i < list_size(lista_archivos); i++)
    {
        archivo_en_memoria_t *arch = list_get(lista_archivos, i);
        // Liberar cada página
        list_destroy_and_destroy_elements(arch->tabla_paginas, free);
        free(arch->file_tag);
        free(arch);
    }
    list_destroy(lista_archivos);
    pthread_mutex_destroy(&mx_memoria);
}

// ======================
// Helpers
// ======================
static uint64_t timestamp_now()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000; // ms
}

// Busca la estructura administrativa de un archivo
static archivo_en_memoria_t *buscar_archivo(const char *file_tag)
{
    for (int i = 0; i < list_size(lista_archivos); i++)
    {
        archivo_en_memoria_t *arch = list_get(lista_archivos, i);
        if (strcmp(arch->file_tag, file_tag) == 0)
        {
            return arch;
        }
    }
    return NULL;
}

// Busca una página DENTRO de la tabla de un archivo específico
static pagina_t *buscar_pagina(const char *file_tag, int num_pagina)
{
    archivo_en_memoria_t *archivo = buscar_archivo(file_tag);
    if (!archivo)
        return NULL;

    for (int i = 0; i < list_size(archivo->tabla_paginas); i++)
    {
        pagina_t *p = list_get(archivo->tabla_paginas, i);
        if (p->numero_pagina == num_pagina)
        {
            return p;
        }
    }
    return NULL;
}

// Encuentra el nombre del archivo dueño de una página (buscando inversamente)
// Necesario para logs y flush cuando solo tenemos el puntero a pagina_t desde el vector de marcos
static char *obtener_nombre_archivo_de_pagina(pagina_t *victima)
{
    for (int i = 0; i < list_size(lista_archivos); i++)
    {
        archivo_en_memoria_t *arch = list_get(lista_archivos, i);
        for (int j = 0; j < list_size(arch->tabla_paginas); j++)
        {
            if (list_get(arch->tabla_paginas, j) == victima)
            {
                return arch->file_tag;
            }
        }
    }
    return "DESCONOCIDO";
}
// ======================
// Algoritmos de Reemplazo
// ======================
static int seleccionar_marco_victima_LRU()
{
    int marco_victima = -1;
    uint64_t min_ts = UINT64_MAX;

    for (int i = 0; i < cant_marcos; i++)
    {
        if (vector_de_marcos[i] != NULL)
        { // Si el marco está ocupado
            if (vector_de_marcos[i]->timestamp < min_ts)
            {
                min_ts = vector_de_marcos[i]->timestamp;
                marco_victima = i;
            }
        }
    }
    return marco_victima;
}

static int seleccionar_marco_victima_CLOCKM()
{
    log_info(worker_logger, "=== CLOCK-M: Iniciando búsqueda de víctima, puntero=%d ===", puntero_clock);

    // Mostrar estado inicial de todos los marcos
    log_info(worker_logger, "Estado inicial de marcos:");
    for (int i = 0; i < cant_marcos; i++)
    {
        pagina_t *p = vector_de_marcos[i];
        if (p)
        {
            char *nombre = obtener_nombre_archivo_de_pagina(p);
            log_info(worker_logger, "  Marco %d: %s/Pag %d - U=%d, M=%d",
                     i, nombre ? nombre : "NULL", p->numero_pagina, p->modificado, p->uso);
            // NO HACER FREE - la función no devuelve memoria nueva
        }
        else
        {
            log_info(worker_logger, "  Marco %d: VACÍO", i);
        }
    }

    // Paso 1: (U=0, M=0) sin modificar bits
    log_info(worker_logger, "CLOCK-M Paso 1: Buscando (U=0, M=0) sin modificar...");
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];
        if (p == NULL)
            continue;

        log_info(worker_logger, "  Revisando marco %d: U=%d, M=%d", idx, p->uso, p->modificado);

        if (!p->uso && !p->modificado)
        {
            log_info(worker_logger, "  ✓ VÍCTIMA ENCONTRADA en Paso 1: marco %d", idx);
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
    }

    // Paso 2: (U=0, M=1) bajando uso
    log_info(worker_logger, "CLOCK-M Paso 2: Buscando (U=0, M=1) bajando bits U...");
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];
        if (p == NULL)
            continue;

        log_info(worker_logger, "  Revisando marco %d: U=%d, M=%d", idx, p->uso, p->modificado);

        if (!p->uso && p->modificado)
        {
            log_info(worker_logger, "  ✓ VÍCTIMA ENCONTRADA en Paso 2: marco %d", idx);
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
        if (p->uso)
        {
            log_info(worker_logger, "  Bajando bit U del marco %d (era U=1)", idx);
            p->uso = false;
        }
    }

    // Paso 3: (U=0, M=0) de nuevo
    log_info(worker_logger, "CLOCK-M Paso 3: Segunda búsqueda de (U=0, M=0)...");
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];
        if (p == NULL)
            continue;

        log_info(worker_logger, "  Revisando marco %d: U=%d, M=%d", idx, p->uso, p->modificado);

        if (!p->uso && !p->modificado)
        {
            log_info(worker_logger, "  ✓ VÍCTIMA ENCONTRADA en Paso 3: marco %d", idx);
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
    }

    // Paso 4: (U=0, M=1) de nuevo
    log_info(worker_logger, "CLOCK-M Paso 4: Segunda búsqueda de (U=0, M=1)...");
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];
        if (p == NULL)
            continue;

        log_info(worker_logger, "  Revisando marco %d: U=%d, M=%d", idx, p->uso, p->modificado);

        if (!p->uso && p->modificado)
        {
            log_info(worker_logger, "  ✓ VÍCTIMA ENCONTRADA en Paso 4: marco %d", idx);
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
    }

    // Fallback
    log_warning(worker_logger, "CLOCK-M: No se encontró víctima, usando puntero actual: %d", puntero_clock);
    return puntero_clock;
}

// Selección según config
static int seleccionar_marco_victima()
{
    if (strcmp(ALGORITMO_REEMPLAZO, "LRU") == 0)
    {
        return seleccionar_marco_victima_LRU();
    }
    return seleccionar_marco_victima_CLOCKM();
}

// ======================
// Comunicación con Storage
// ======================
static bool enviar_pagina_storage(uint32_t query_id, const char *file_tag, int num_pagina, void *origen, char **out_error_msg)
{
    // Parsear file_tag "MATERIAS:BASE" -> "MATERIAS" y "BASE"
    char *file_tag_copy = strdup(file_tag);
    char *nombreFile = strtok(file_tag_copy, ":");
    char *tagFile = strtok(NULL, ":");
    if (!nombreFile || !tagFile)
    {
        log_error(worker_logger, "Error: file_tag inválido '%s'", file_tag);
        if (out_error_msg)
            *out_error_msg = strdup("file_tag inválido");
        free(file_tag_copy);
        return false;
    }

    int direccion_base = num_pagina * BLOCK_SIZE;

    // Crear buffer con: nombreFile, tagFile, num_bloque, contenido
    t_buffer *buffer = crear_buffer();
    add_uint32_to_buffer(buffer, query_id);
    add_string_to_buffer(buffer, nombreFile);
    add_string_to_buffer(buffer, tagFile);
    add_int_to_buffer(buffer, direccion_base);
    add_to_buffer(buffer, origen, BLOCK_SIZE);

    // Enviar OP_WRITE_BLOCK al Storage
    t_paquete *paquete = crear_paquete(OP_WRITE_BLOCK, buffer);
    enviar_paquete(paquete, socket_storage);

    free(file_tag_copy);
    free(buffer);
    free(paquete);

    // Recibir confirmación del Storage
    op_code codigo;
    if (recv(socket_storage, &codigo, sizeof(op_code), MSG_WAITALL) <= 0)
    {
        log_error(worker_logger, "Error recibiendo respuesta de OP_WRITE_BLOCK");
        if (out_error_msg)
            *out_error_msg = strdup("Error recibiendo respuesta del Storage");
        return false;
    }

    if (codigo != OP_WRITE_BLOCK)
    {
        log_error(worker_logger, "Respuesta inesperada del Storage: %d", codigo);
        if (out_error_msg)
            *out_error_msg = strdup("Respuesta inesperada del Storage");
        return false;
    }

    // Extraer y verificar el código de estado
    t_buffer *buffer_resp = recv_buffer(socket_storage);
    if (!buffer_resp)
    {
        log_error(worker_logger, "Query %d: Error al recibir buffer de confirmación del Storage", query_id);
        if (out_error_msg)
            *out_error_msg = strdup("Error al recibir buffer de confirmación del Storage");
        return false;
    }

    // Extraer código de estado (0 = éxito, -1 = error)
    int status_code = extraer_int_de_buffer(buffer_resp);

    // Extraer mensaje de error si existe (el buffer tiene más datos después del int)
    char *mensaje_error = NULL;
    if (status_code != 0 && buffer_resp->size > 0)
    {
        mensaje_error = extraer_string_de_buffer(buffer_resp);
    }

    free(buffer_resp->stream);
    free(buffer_resp);

    if (status_code != 0)
    {
        if (mensaje_error && strlen(mensaje_error) > 0)
        {
            log_error(worker_logger, "Query %d: Error al escribir página %d de %s - %s",
                      query_id, num_pagina, file_tag, mensaje_error);

            if (out_error_msg)
                *out_error_msg = strdup(mensaje_error);
        }
        else
        {
            log_error(worker_logger, "Query %d: Storage reportó error (código %d) al escribir página %d de %s",
                      query_id, status_code, num_pagina, file_tag);

            if (out_error_msg)
            {
                char temp[256];
                snprintf(temp, sizeof(temp), "Storage reportó error (código %d)", status_code);
                *out_error_msg = strdup(temp);
            }
        }

        if (mensaje_error)
            free(mensaje_error);
        return false;
    }

    return true;
}

static bool solicitar_pagina_storage(uint32_t query_id, char *file_tag, int num_pagina, void *destino)
{
    // Parsear file_tag "MATERIAS:BASE" -> "MATERIAS" y "BASE"
    char *file_tag_copy = strdup(file_tag);
    char *nombreFile = strtok(file_tag_copy, ":");
    char *tagFile = strtok(NULL, ":");

    if (!nombreFile || !tagFile)
    {
        log_error(worker_logger, "Error: file_tag inválido '%s'", file_tag);
        free(file_tag_copy);
        return false;
    }

    int direccion_base = num_pagina * BLOCK_SIZE;

    // Crear buffer con: nombreFile, tagFile, num_bloque
    t_buffer *buffer = crear_buffer();
    add_uint32_to_buffer(buffer, query_id);
    add_string_to_buffer(buffer, nombreFile);
    add_string_to_buffer(buffer, tagFile);
    add_int_to_buffer(buffer, direccion_base); // número de bloque lógico

    // Enviar OP_READ_BLOCK al Storage
    t_paquete *paquete = crear_paquete(OP_READ_BLOCK, buffer);
    enviar_paquete(paquete, socket_storage);

    free(file_tag_copy);
    free(buffer);
    free(paquete);

    op_code codigo;
    if (recv(socket_storage, &codigo, sizeof(op_code), MSG_WAITALL) <= 0)
    {
        log_error(worker_logger, "Error recibiendo respuesta de OP_READ_BLOCK");
        return false;
    }

    if (codigo != OP_READ_BLOCK)
    {
        log_error(worker_logger, "Respuesta inesperada del Storage: %d", codigo);
        return false;
    }

    t_buffer *buffer_resp = recv_buffer(socket_storage);

    if (!buffer_resp)
    {
        log_error(worker_logger, "Query %d: Error al recibir buffer de lectura del Storage", query_id);
        return false;
    }

    int status_code = extraer_int_de_buffer(buffer_resp);
    char* mensaje = extraer_string_de_buffer(buffer_resp);

    if (status_code != 0)
    {
        // Es un error
        if (mensaje && strlen(mensaje) > 0)
        {
            log_error(worker_logger, "Query %d: Error al leer página %d de %s - %s",
                      query_id, num_pagina, file_tag, mensaje);
        }
        else
        {
            log_error(worker_logger, "Query %d: Storage reportó error (código %d) al leer página %d de %s",
                      query_id, status_code, num_pagina, file_tag);
        }

        if (mensaje) free(mensaje);
        free(buffer_resp->stream);
        free(buffer_resp);
        return false;
    }

    if (mensaje) free(mensaje);

    void *datos = extraer_de_buffer(buffer_resp);

    if (!datos)
    {
        log_error(worker_logger, "Query %d: Error al extraer datos del bloque", query_id);
        free(buffer_resp->stream);
        free(buffer_resp);
        return false;
    }

    memcpy(destino, datos, BLOCK_SIZE);

    free(datos);
    free(buffer_resp->stream);
    free(buffer_resp);
    return true;
}

// ======================
// Gestión de Marcos Libres
// ======================
static int obtener_marco_libre()
{
    for (int i = 0; i < cant_marcos; i++)
    {
        if (vector_de_marcos[i] == NULL)
        {
            return i;
        }
    }
    return -1; // Lleno
}
// ======================
// Manejo de páginas
// ======================
static pagina_t *cargar_pagina(const char *file_tag, int num_pagina, uint32_t query_id)
{
    // 1. Buscar o crear la estructura del archivo
    archivo_en_memoria_t *archivo = buscar_archivo(file_tag);
    if (!archivo)
    {
        archivo = malloc(sizeof(archivo_en_memoria_t));
        archivo->file_tag = strdup(file_tag);
        archivo->tabla_paginas = list_create();
        list_add(lista_archivos, archivo);
    }

    int marco_asignado = obtener_marco_libre();

    // Si no hay libres, ejecutar reemplazo
    if (marco_asignado == -1)
    {
        marco_asignado = seleccionar_marco_victima();
        pagina_t *victima = vector_de_marcos[marco_asignado];

        char *nombre_victima = obtener_nombre_archivo_de_pagina(victima);

        log_info(worker_logger, "## Query <%d>: Se reemplaza la página <%s>/<%d> por la <%s>/<%d>",
                 query_id, nombre_victima, victima->numero_pagina, file_tag, num_pagina);

        if (victima->modificado)
        {
            // Flush victima
            int offset_fisico_victima = victima->marco * BLOCK_SIZE;
            bool flush_exitoso = enviar_pagina_storage(query_id, nombre_victima, victima->numero_pagina,
                                                       (char *)memoria_interna + offset_fisico_victima, NULL);
            if (!flush_exitoso)
            {
                log_error(worker_logger, "Query %d: ERROR CRÍTICO - No se pudo escribir al Storage la página víctima. Abortando carga.", query_id);
                free(nombre_victima);
                return NULL;
            }
        }

        // IMPORTANTE: Eliminar la víctima de SU tabla de páginas
        archivo_en_memoria_t *arch_victima = buscar_archivo(nombre_victima);
        if (arch_victima)
        {
            // Buscar y remover el puntero de la lista
            for (int i = 0; i < list_size(arch_victima->tabla_paginas); i++)
            {
                if (list_get(arch_victima->tabla_paginas, i) == victima)
                {
                    list_remove(arch_victima->tabla_paginas, i);
                    break;
                }
            }
        }
        free(victima);                           // Liberar la estructura de la página vieja
        vector_de_marcos[marco_asignado] = NULL; // Liberar marco momentáneamente
    }

    // Crear nueva página
    pagina_t *nueva = malloc(sizeof(pagina_t));
    nueva->numero_pagina = num_pagina;
    nueva->marco = marco_asignado;
    nueva->uso = true;
    nueva->modificado = false;
    nueva->timestamp = timestamp_now();

    // Agregar a la tabla del archivo
    list_add(archivo->tabla_paginas, nueva);

    // Actualizar vector de marcos (Física)
    vector_de_marcos[marco_asignado] = nueva;

    // Traer datos del Storage
    int offset_fisico = marco_asignado * BLOCK_SIZE;
    bool carga_exitosa = solicitar_pagina_storage(query_id, file_tag, num_pagina, (char *)memoria_interna + offset_fisico);

    if (!carga_exitosa)
    {
        // Falló la carga desde Storage, limpiar y retornar NULL
        // (El error ya fue logueado por solicitar_pagina_storage)

        // Remover de la tabla del archivo
        list_remove(archivo->tabla_paginas, list_size(archivo->tabla_paginas) - 1);

        // Liberar la estructura y el marco
        vector_de_marcos[marco_asignado] = NULL;
        free(nueva);

        return NULL;
    }

    // "Query <QUERY_ID>: - Memoria Add - File: <FILE> - Tag: <TAG> - Pagina: <NUMERO_PAGINA> - Marco: <NUMERO_MARCO>"
    char *temp_tag = strdup(file_tag);
    char *fname = strtok(temp_tag, ":");
    char *ftag = strtok(NULL, ":");

    log_info(worker_logger, "Query <%d>: - Memoria Add - File: <%s> - Tag: <%s> - Pagina: <%d> - Marco:<%d>",
             query_id, fname, ftag, num_pagina, marco_asignado);

    free(temp_tag);
    return nueva;
}

// ======================
// Acceso
// ======================
bool memoria_escribir(uint32_t query_id, const char *file_tag, int direccion, const char *valor)
{
    int longitud_valor = strlen(valor);
    int bytes_escritos = 0;

    // Mover el lock fuera del bucle para atomizar toda la operación WRITE
    pthread_mutex_lock(&mx_memoria);

    while (bytes_escritos < longitud_valor)
    {
        int direccion_actual = direccion + bytes_escritos;
        int pagina_logica = direccion_actual / BLOCK_SIZE;
        int offset = direccion_actual % BLOCK_SIZE;

        int bytes_disponibles_en_pagina = BLOCK_SIZE - offset;
        int bytes_a_escribir = (longitud_valor - bytes_escritos < bytes_disponibles_en_pagina)
                                   ? (longitud_valor - bytes_escritos)
                                   : bytes_disponibles_en_pagina;

        pagina_t *pag = buscar_pagina(file_tag, pagina_logica);

        if (!pag)
        {
            // Log obligatorio Miss
            char *temp_tag = strdup(file_tag);
            char *fname = strtok(temp_tag, ":");
            char *ftag = strtok(NULL, ":");
            log_info(worker_logger, "Query <%d>: - Memoria Miss - File: <%s> - Tag: <%s> - Pagina: <%d>",
                     query_id, fname, ftag, pagina_logica);
            free(temp_tag);

            // Cargar página (Manejo de Reemplazo/Asignación)
            pag = cargar_pagina(file_tag, pagina_logica, query_id);
            if (!pag)
            {
                pthread_mutex_unlock(&mx_memoria);
                // Si falla al cargar, abortar la query
                log_error(worker_logger, "Query %d: FALLO AL CARGAR PÁGINA %d de %s. Abortando.",
                          query_id, pagina_logica, file_tag);
                return false;
            }
        }

        usleep(RETARDO_MEMORIA * 1000);

        int dir_fisica = (pag->marco * BLOCK_SIZE) + offset;

        // Ejecutar la escritura en el marco físico
        memcpy((char *)memoria_interna + dir_fisica, valor + bytes_escritos, bytes_a_escribir);

        pag->modificado = true;
        pag->uso = true;
        pag->timestamp = timestamp_now();

        // Log con File:Tag incluido
        log_info(worker_logger, "Query <%d>: Acción: <ESCRIBIR> en <%s> - Dir. Física: <%d> - Bytes: <%d> - Valor: <%.*s>",
                 query_id, file_tag, dir_fisica, bytes_a_escribir, bytes_a_escribir, valor + bytes_escritos);

        // Actualizar el contador del loop
        bytes_escritos += bytes_a_escribir;
    }

    // Desbloquear al finalizar la instrucción WRITE completa
    pthread_mutex_unlock(&mx_memoria);

    return true;
}

char *memoria_leer(uint32_t query_id, const char *file_tag, int direccion, int tamanio)
{
    char *buffer_resultado = malloc(tamanio + 1);
    if (!buffer_resultado)
        return NULL;

    int bytes_leidos = 0;

    pthread_mutex_lock(&mx_memoria);

    while (bytes_leidos < tamanio)
    {
        int direccion_actual = direccion + bytes_leidos;
        int pagina_logica = direccion_actual / BLOCK_SIZE;
        int offset = direccion_actual % BLOCK_SIZE;

        int bytes_disponibles_en_pagina = BLOCK_SIZE - offset;
        int bytes_a_leer = (tamanio - bytes_leidos < bytes_disponibles_en_pagina)
                               ? (tamanio - bytes_leidos)
                               : bytes_disponibles_en_pagina;

        pagina_t *pag = buscar_pagina(file_tag, pagina_logica);

        if (!pag)
        {
            // Log obligatorio Miss
            char *temp_tag = strdup(file_tag);
            char *fname = strtok(temp_tag, ":");
            char *ftag = strtok(NULL, ":");
            log_info(worker_logger, "Query <%d>: - Memoria Miss - File: <%s> - Tag: <%s> - Pagina: <%d>",
                     query_id, fname, ftag, pagina_logica);
            free(temp_tag);

            pag = cargar_pagina(file_tag, pagina_logica, query_id);
            if (!pag)
            {
                pthread_mutex_unlock(&mx_memoria);
                free(buffer_resultado);
                return NULL;
            }
        }

        usleep(RETARDO_MEMORIA * 1000);

        int dir_fisica = (pag->marco * BLOCK_SIZE) + offset;
        memcpy(buffer_resultado + bytes_leidos, (char *)memoria_interna + dir_fisica, bytes_a_leer);

        pag->uso = true;
        pag->timestamp = timestamp_now();

        log_info(worker_logger, "Query <%d>: Acción: <LEER> - Dirección Física: <%d> - Bytes: <%d>",
                 query_id, dir_fisica, bytes_a_leer);

        bytes_leidos += bytes_a_leer;
    }

    pthread_mutex_unlock(&mx_memoria);

    buffer_resultado[tamanio] = '\0';

    log_info(worker_logger, "Query <%d>: Lectura completa - Total bytes: <%d> - Valor: <%s>",
             query_id, tamanio, buffer_resultado);

    return buffer_resultado;
}
// ======================
// Mantenimiento
// ======================
bool flush_file(const char *file_tag, uint32_t query_id, char **out_error_msg)
{
    pthread_mutex_lock(&mx_memoria);

    archivo_en_memoria_t *archivo = buscar_archivo(file_tag);
    if (!archivo)
    {
        pthread_mutex_unlock(&mx_memoria);
        return true;
    }

    bool exito_total = true;

    for (int i = 0; i < list_size(archivo->tabla_paginas); i++)
    {
        pagina_t *p = list_get(archivo->tabla_paginas, i);
        if (p->modificado)
        {
            log_info(worker_logger, "Query %d: FLUSH pagina %d del File %s",
                     query_id, p->numero_pagina, file_tag);

            int offset = p->marco * BLOCK_SIZE;

            // VERIFICAR SI EL FLUSH FALLÓ
            char *error_storage = NULL;
            if (!enviar_pagina_storage(query_id, file_tag, p->numero_pagina,
                                       (char *)memoria_interna + offset, &error_storage))
            {
                log_error(worker_logger, "Query %d: Error al hacer flush de página %d de %s",
                          query_id, p->numero_pagina, file_tag);

                // Propagar el mensaje de error del Storage
                if (out_error_msg && error_storage)
                    *out_error_msg = strdup(error_storage);

                if (error_storage)
                    free(error_storage);

                exito_total = false;
                break; // Abortar en el primer error
            }

            // Solo marcar como no modificado si se escribió exitosamente
            p->modificado = false;
        }
    }

    pthread_mutex_unlock(&mx_memoria);
    return exito_total;
}

void flush_todas_las_paginas(uint32_t query_id)
{
    pthread_mutex_lock(&mx_memoria);

    // Iterar sobre marcos ocupados es más rápido que iterar archivos
    for (int i = 0; i < cant_marcos; i++)
    {
        pagina_t *p = vector_de_marcos[i];
        if (p != NULL && p->modificado)
        {
            char *fname = obtener_nombre_archivo_de_pagina(p);

            log_info(worker_logger, "Query %d: FLUSH (Global) pagina %d del File %s",
                     query_id, p->numero_pagina, fname);

            int offset = p->marco * BLOCK_SIZE;
            if (enviar_pagina_storage(query_id, fname, p->numero_pagina, (char *)memoria_interna + offset, NULL))
            {
                p->modificado = false;
            }
        }
    }
    pthread_mutex_unlock(&mx_memoria);
}

void liberar_paginas_file(const char *file_tag, uint32_t query_id)
{
    pthread_mutex_lock(&mx_memoria);

    // 1. Buscar el archivo
    int idx_archivo = -1;
    archivo_en_memoria_t *archivo = NULL;

    for (int i = 0; i < list_size(lista_archivos); i++)
    {
        archivo_en_memoria_t *a = list_get(lista_archivos, i);
        if (strcmp(a->file_tag, file_tag) == 0)
        {
            archivo = a;
            idx_archivo = i;
            break;
        }
    }

    if (archivo)
    {
        // 2. Iterar sus páginas para liberar marcos físicos
        for (int i = 0; i < list_size(archivo->tabla_paginas); i++)
        {
            pagina_t *p = list_get(archivo->tabla_paginas, i);

            // Log Liberación [cite: 251]
            char *temp = strdup(file_tag);
            char *fn = strtok(temp, ":");
            char *ft = strtok(NULL, ":");
            log_info(worker_logger, "Query <%d>: Se libera el Marco: <%d> perteneciente al - File: <%s> - Tag: <%s>",
                     query_id, p->marco, fn, ft);
            free(temp);

            // Marcar marco como libre en el vector físico
            vector_de_marcos[p->marco] = NULL;
            free(p);
        }
        // 3. Destruir la tabla y remover archivo de la lista global
        list_destroy(archivo->tabla_paginas);
        free(archivo->file_tag);
        free(archivo);
        list_remove(lista_archivos, idx_archivo);
    }

    pthread_mutex_unlock(&mx_memoria);
}