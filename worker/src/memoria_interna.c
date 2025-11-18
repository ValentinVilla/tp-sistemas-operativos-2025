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
    // Paso 1: (0, 0) sin modificar
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];

        if (p == NULL)
            continue; // Marco vacío (no debería pasar si llegamos acá)

        if (!p->uso && !p->modificado)
        {
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
    }

    // Paso 2: (0, 1) bajando uso
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];

        if (p == NULL)
            continue;

        if (!p->uso && p->modificado)
        {
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
        if (p->uso)
            p->uso = false;
    }

    // Paso 3: (0, 0) de nuevo
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];
        if (p == NULL)
            continue;

        if (!p->uso && !p->modificado)
        {
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
    }

    // Paso 4: (0, 1) de nuevo
    for (int i = 0; i < cant_marcos; i++)
    {
        int idx = (puntero_clock + i) % cant_marcos;
        pagina_t *p = vector_de_marcos[idx];
        if (p == NULL)
            continue;

        if (!p->uso && p->modificado)
        {
            puntero_clock = (idx + 1) % cant_marcos;
            return idx;
        }
    }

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
static bool enviar_pagina_storage(const char *file_tag, int num_pagina, void *origen)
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

    // Crear buffer con: nombreFile, tagFile, num_bloque, contenido
    t_buffer *buffer = crear_buffer();
    add_string_to_buffer(buffer, nombreFile);
    add_string_to_buffer(buffer, tagFile);
    add_int_to_buffer(buffer, num_pagina);     // número de bloque lógico
    add_to_buffer(buffer, origen, BLOCK_SIZE); // contenido del bloque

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
        return false;
    }

    if (codigo != OP_WRITE_BLOCK)
    {
        log_error(worker_logger, "Respuesta inesperada del Storage: %d", codigo);
        return false;
    }

    // Recibir buffer de confirmación (puede estar vacío o con código de estado)
    t_buffer *buffer_resp = recv_buffer(socket_storage);
    if (buffer_resp)
    {
        free(buffer_resp->stream);
        free(buffer_resp);
    }

    return true;
}

static bool solicitar_pagina_storage(const char *file_tag, int num_pagina, void *destino)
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

    // Crear buffer con: nombreFile, tagFile, num_bloque
    t_buffer *buffer = crear_buffer();
    add_string_to_buffer(buffer, nombreFile);
    add_string_to_buffer(buffer, tagFile);
    add_int_to_buffer(buffer, num_pagina); // número de bloque lógico

    // Enviar OP_READ_BLOCK al Storage
    t_paquete *paquete = crear_paquete(OP_READ_BLOCK, buffer);
    enviar_paquete(paquete, socket_storage);

    free(file_tag_copy);
    free(buffer);
    free(paquete);

    // Recibir respuesta del Storage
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

    // Recibir el buffer con los datos del bloque
    t_buffer *buffer_resp = recv_buffer(socket_storage);
    if (!buffer_resp)
    {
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

        log_info(worker_logger, "## Query %d: Se reemplaza la página %s/%d por la %s/%d",
                 query_id, nombre_victima, victima->numero_pagina, file_tag, num_pagina);

        if (victima->modificado)
        {
            // Flush victima (usando arithmetic pointer casting correctamente)
            int offset_fisico = marco_asignado * BLOCK_SIZE;
            enviar_pagina_storage(nombre_victima, victima->numero_pagina, (char *)memoria_interna + offset_fisico);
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
    solicitar_pagina_storage(file_tag, num_pagina, (char *)memoria_interna + offset_fisico);

    // Log obligatorio enunciado [cite: 262]
    // "Query <QUERY_ID>: - Memoria Add - File: <FILE> - Tag: <TAG> - Pagina: <NUMERO_PAGINA> - Marco: <NUMERO_MARCO>"
    char *temp_tag = strdup(file_tag);
    char *fname = strtok(temp_tag, ":");
    char *ftag = strtok(NULL, ":");

    log_info(worker_logger, "Query %d: - Memoria Add - File: %s - Tag: %s - Pagina: %d - Marco: %d",
             query_id, fname, ftag, num_pagina, marco_asignado);

    free(temp_tag);
    return nueva;
}

// ======================
// Acceso
// ======================
void memoria_escribir(uint32_t query_id, const char *file_tag, int direccion, const char *valor)
{
    int pagina_logica = direccion / BLOCK_SIZE;
    int offset = direccion % BLOCK_SIZE;

    pthread_mutex_lock(&mx_memoria);

    pagina_t *pag = buscar_pagina(file_tag, pagina_logica);

    if (!pag)
    {
        // Log obligatorio enunciado [cite: 260]
        char *temp_tag = strdup(file_tag);
        char *fname = strtok(temp_tag, ":");
        char *ftag = strtok(NULL, ":");
        log_info(worker_logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d",
                 query_id, fname, ftag, pagina_logica);
        free(temp_tag);

        pag = cargar_pagina(file_tag, pagina_logica, query_id);
    }

    usleep(RETARDO_MEMORIA * 1000);

    int dir_fisica = (pag->marco * BLOCK_SIZE) + offset;

    // Escritura con cast correcto
    memcpy((char *)memoria_interna + dir_fisica, valor, strlen(valor)); // Ojo: strlen o BLOCK_SIZE?
    // Nota: WRITE escribe string, así que strlen está bien.

    pag->modificado = true;
    pag->uso = true;
    pag->timestamp = timestamp_now();

    log_info(worker_logger, "Query %d: Acción: ESCRIBIR - Dirección Física: %d - Valor: %s",
             query_id, dir_fisica, valor);

    pthread_mutex_unlock(&mx_memoria);
}

char *memoria_leer(uint32_t query_id, const char *file_tag, int direccion, int tamanio)
{
    int pagina_logica = direccion / BLOCK_SIZE;
    int offset = direccion % BLOCK_SIZE;

    pthread_mutex_lock(&mx_memoria);

    pagina_t *pag = buscar_pagina(file_tag, pagina_logica);

    if (!pag)
    {
        // Log obligatorio Miss
        char *temp_tag = strdup(file_tag);
        char *fname = strtok(temp_tag, ":");
        char *ftag = strtok(NULL, ":");
        log_info(worker_logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d",
                 query_id, fname, ftag, pagina_logica);
        free(temp_tag);

        pag = cargar_pagina(file_tag, pagina_logica, query_id);
    }

    usleep(RETARDO_MEMORIA * 1000);

    int dir_fisica = (pag->marco * BLOCK_SIZE) + offset;
    char *buffer = malloc(tamanio + 1);
    memcpy(buffer, (char *)memoria_interna + dir_fisica, tamanio);
    buffer[tamanio] = '\0';

    pag->uso = true;
    pag->timestamp = timestamp_now();

    log_info(worker_logger, "Query %d: Acción: LEER - Dirección Física: %d - Valor: %s",
             query_id, dir_fisica, buffer);

    pthread_mutex_unlock(&mx_memoria);
    return buffer;
}

// ======================
// Mantenimiento
// ======================
void flush_file(const char *file_tag, uint32_t query_id)
{
    pthread_mutex_lock(&mx_memoria);

    archivo_en_memoria_t *archivo = buscar_archivo(file_tag);
    if (archivo)
    {
        for (int i = 0; i < list_size(archivo->tabla_paginas); i++)
        {
            pagina_t *p = list_get(archivo->tabla_paginas, i);
            if (p->modificado)
            {
                // Log [cite: 218] se infiere del contexto
                log_info(worker_logger, "Query %d: FLUSH pagina %d del File %s",
                         query_id, p->numero_pagina, file_tag);

                int offset = p->marco * BLOCK_SIZE;
                if (enviar_pagina_storage(file_tag, p->numero_pagina, (char *)memoria_interna + offset))
                {
                    p->modificado = false;
                }
            }
        }
    }
    pthread_mutex_unlock(&mx_memoria);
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
            if (enviar_pagina_storage(fname, p->numero_pagina, (char *)memoria_interna + offset))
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
            log_info(worker_logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s",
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
