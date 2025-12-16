#include "util.h"

UtilizadorConectado users_conectados[MAX_USERS];
int num_users = 0;
ServicoAgendado servicos[100];
int num_servicos = 0;
VeiculoAtivo veiculos[MAX_VEICULOS];
int num_veiculos = 0;
int max_veiculos = 0; 
long tempo_atual = 0;
int proximo_id_servico = 1;
int running = 1;
float kms_percorridos = 0;

pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
pthread_t t_admin;

void cancelar(PEDIDO_CLIENTE *p, RESPOSTA *r);
void logout(int idx, RESPOSTA *r);
void terminar_admin();
void *monitorizar_veiculos(void *arg);


void desligar(int sig) {
    printf("[Controlador] Sinal %d recebido. A encerrar...\n", sig);
    terminar_admin();

    pthread_cancel(t_admin);
}

void terminar_admin(){
    printf("[Controlador] A encerrar. A fechar FIFO e a terminar %d utilizadores, %d servicos.\n", num_users, num_servicos + num_veiculos);

    for(int i=0; i < num_veiculos; i++) {
        if(veiculos[i].id_servico != -1){
            printf("[Controlador] A terminar veiculo PID %d (Sinal SIGUSR1)\n", veiculos[i].pid_processo);
            kill(veiculos[i].pid_processo, SIGUSR1);
        }
    }

    sleep(1); //para a thread fazer o waitpid e limpar

    for (int i = num_users - 1; i >= 0; i--)
    {
        RESPOSTA tmp;
        
        char cli_fifo[100];
        strcpy(tmp.mensagem, "[Controlador] Servidor a encerrar. A terminar.");
        tmp.status = 5;
        tmp.tipo_resposta = RESPOSTA_CONTROLADOR;
        tmp.dados[0] = '\0';
        sprintf(cli_fifo, CLI_FIFO, users_conectados[i].pid);
        int fd_cli = open(cli_fifo, O_WRONLY); 
        if (fd_cli != -1) {
            write(fd_cli, &tmp, sizeof(tmp));
            close(fd_cli);
        }

        logout(i, &tmp);

    }

    running = 0;
}

void login(PEDIDO_CLIENTE *p, RESPOSTA *r) {
    printf("[Controlador] LOGIN de '%s' (PID: %d)\n", p->username, p->pid_cliente);
    // verifica o limite de utilizadores
    if (num_users >= MAX_USERS) {
        strcpy(r->mensagem, "[Erro] Limite maximo de utilizadores atingido.");
        printf("[Controlador] Erro ao fazer login de '%s': limite atingido.\n", p->username);
        r->status = -1;
        return;
    }

    // verifica se ja tem user com esse nome
    for (int i = 0; i < num_users; i++) {
        if (strcmp(users_conectados[i].username, p->username) == 0) {
            strcpy(r->mensagem, "[Erro] Utilizador ja existe.");
            printf("[Controlador] Erro ao fazer login de '%s': ja existe.\n", p->username);
            r->status = -1;
            return;
        }
    }
    // adiciona novo utilizador
    strcpy(users_conectados[num_users].username, p->username);
    users_conectados[num_users].pid = p->pid_cliente;
    users_conectados[num_users].em_viagem = 0;
    num_users++;

    strcpy(r->mensagem, "[Sucesso] Login efetuado com sucesso!");
    printf("[Controlador] Utilizador '%s' fez login com sucesso.\n", p->username);
    r->tipo_resposta = RESPOSTA_CONTROLADOR;
    r->status = 0;
}

void logout(int idx, RESPOSTA *r) {
    printf("[Controlador] LOGOUT de '%s'\n", users_conectados[idx].username);
            
    if(users_conectados[idx].em_viagem) {
        strcpy(r->mensagem, "[Erro] Nao e possivel fazer logout durante uma viagem.");
        printf("[Controlador] Erro ao fazer logout de '%s': em viagem.\n", users_conectados[idx].username);
        r->status = -1;
        r->tipo_resposta = RESPOSTA_CONTROLADOR;
        r->dados[0] = '\0';
        return;
    } else {
        // nao esta em viagem mas pode ter carros a espera de um entrar caso tenha cancela esse carro
        for (int i = 0; i < num_veiculos; i++) {
            if (veiculos[i].pid_cliente == users_conectados[idx].pid) {
                printf("[Controlador] A terminar veiculo PID %d (Sinal SIGUSR1) por logout do cliente.\n", veiculos[i].pid_processo);
                kill(veiculos[i].pid_processo, SIGUSR1);
            }
        }
    }

    PEDIDO_CLIENTE tmp;
    tmp.tipo_pedido = CANCELAR;
    tmp.pid_cliente = users_conectados[idx].pid;
    strcpy(tmp.username, users_conectados[idx].username);

    //servicos agendados
    for (int i = 0; i < num_servicos; i++)
    {
        if(servicos[i].pid_cliente == users_conectados[idx].pid) {
            sprintf(tmp.args[0], "%d", servicos[i].id_servico);
            cancelar(&tmp, r);
            i--;
        }
    }

    // remove o utilizador e mete o ultimo no lugar
    users_conectados[idx] = users_conectados[num_users - 1];
    num_users--;
    strcpy(r->mensagem, "[Sucesso] Logout efetuado com sucesso.");
    printf("[Controlador] Utilizador '%s' fez logout com sucesso.\n", tmp.username);
    r->status = 0;
    
    
}

void agendar(PEDIDO_CLIENTE *p, RESPOSTA *r) {
    printf("[Controlador] AGENDAR de '%s' (PID: %d)\n", p->username, p->pid_cliente);

    ServicoAgendado *s = &servicos[num_servicos];
    s->id_servico = proximo_id_servico++;
    s->pid_cliente = p->pid_cliente;
    s->podelancar = 0;

    char * endptr;
    long hora_input = strtol(p->args[0], &endptr, 10);
    s->hora_inicio = hora_input; 
    
    strcpy(s->local, p->args[1]);
    s->distancia = strtol(p->args[2], &endptr, 10);
    
    // se agendar para o passado da erro
    if(s->hora_inicio < tempo_atual) {
        proximo_id_servico--;
        r->status = -1;
        sprintf(r->mensagem, "[ERRO] Hora de agendamento no passado. Tempo atual: %ld.", tempo_atual);
        printf("[Controlador] Erro ao agendar servico para PID %d: hora no passado.\n", p->pid_cliente);
    } else {

        char * endptr;
        long hora_input = strtol(p->args[0], &endptr, 10);
        s->hora_inicio = hora_input; 
        
        strcpy(s->local, p->args[1]);
        s->distancia = strtol(p->args[2], &endptr, 10);

        sprintf(r->mensagem, "[Sucesso] Agendado ID %d para T=%ld (Faltam %ld seg).", 
                s->id_servico, s->hora_inicio, s->hora_inicio - tempo_atual);

        printf("[Controlador] Novo agendamento: ID %d @ T=%ld (User PID %d)\n", s->id_servico, s->hora_inicio, p->pid_cliente);
        r->status = 0;
        num_servicos++;
    }
}

void cancelar(PEDIDO_CLIENTE *p, RESPOSTA *r) {
    printf("[Controlador] CANCELAR de '%s' (PID: %d)\n", p->username, p->pid_cliente);

    int id_cancelar = atoi(p->args[0]);
    int encontrado = 0;
    for(int i=0; i<num_servicos; i++) {
        if (servicos[i].pid_cliente == p->pid_cliente) {
            if (id_cancelar == 0 || servicos[i].id_servico == id_cancelar) {
                
                printf("[Controlador] A cancelar servico ID %d (pedido por PID %d)\n", servicos[i].id_servico, p->pid_cliente);
                if(id_cancelar == 0){
                    sprintf(r->mensagem, "[Sucesso] Todos os servicos agendados foram cancelados.");
                } else {
                    sprintf(r->mensagem, "[Sucesso] Servico ID %d cancelado.", servicos[i].id_servico);
                }
                r->status = 0;
                encontrado = 1;
                servicos[i] = servicos[num_servicos - 1];
                num_servicos--;
                i--;
                if (id_cancelar != 0 && encontrado) {
                    break;
                }
            }
        } 
    }    
    if (encontrado == 0) {
        strcpy(r->mensagem, "[Erro] Nao ha servicos agendados com esse ID para cancelar.");
        printf("[Controlador] Erro ao cancelar servico para PID %d: nao encontrado.\n", p->pid_cliente);
        r->status = -1;
    }

}

void consultar(PEDIDO_CLIENTE *p, RESPOSTA *r) {
    printf("[Controlador] CONSULTAR de '%s' (PID: %d)\n", p->username, p->pid_cliente);

    char lista[1000] = "";
    char linha[200];
    int count = 0;

    sprintf(lista, "Agendamentos:");
    for(int i = 0; i < num_servicos; i++) {
        if(servicos[i].pid_cliente == p->pid_cliente) {
            long faltam = servicos[i].hora_inicio - tempo_atual;
            
            sprintf(linha, "\n- ID: %d | Hora: %ld (Faltam: %lds) | Local: %s | Dist: %ld km", 
                    servicos[i].id_servico, 
                    servicos[i].hora_inicio, 
                    faltam,
                    servicos[i].local,
                    servicos[i].distancia);
            
            if (strlen(lista) + strlen(linha) < sizeof(lista) - 1) {
                strcat(lista, linha);
            }
            count++;
        }
    }

    if (count == 0) {
        strcpy(r->mensagem, "[Consulta] Nao tens servicos agendados pendentes.");
    } else {
        strncpy(r->mensagem, lista, sizeof(r->mensagem) - 1);
        r->mensagem[sizeof(r->mensagem) - 1] = '\0';
    }
    
    r->status = 0;
    
}

void comandos_admin() {
    char buf[100];
    int n = read(STDIN_FILENO, buf, 99);
    int id_cancelar;

    if (n > 0) {
        buf[n] = '\0';
        if (buf[n-1] == '\n') buf[n-1] = '\0';

        pthread_mutex_lock(&lock);
        
        if (strlen(buf) == 0) return; 

        printf("[ADMIN CMD]: '%s'\n", buf);

        if (strncmp(buf, "listar", 6) == 0) {
            if(buf[6] != '\0') {
                printf("Sintaxe: listar\n");
                pthread_mutex_unlock(&lock);
                return;
            }
            printf("--- Servicos Agendados ---\n");
            if(num_servicos == 0) printf("(Nenhum servico agendado)\n");
            for(int i=0; i<num_servicos; i++) 
                printf("ID: %d | Hora Agendada: %ld | Cliente PID: %d\n", servicos[i].id_servico, servicos[i].hora_inicio, servicos[i].pid_cliente);
            printf("--------------------------\n");
        } else if (strncmp(buf, "utiliz", 6) == 0) {
            if(buf[6] != '\0') {
                printf("Sintaxe: utiliz\n");
                pthread_mutex_unlock(&lock);
                return;
            }
            printf("--- Utilizadores ---\n");
            for(int i=0; i<num_users; i++){
                printf("- %s (PID: %d) ", users_conectados[i].username, users_conectados[i].pid);

                for (int j = 0; j < num_servicos; j++) {
                    if (servicos[j].pid_cliente == users_conectados[i].pid && users_conectados[i].em_viagem == 0) {
                        printf(" A espera de carro");
                        break;
                    }
                }

                if (users_conectados[i].em_viagem)
                {
                    printf(" Em viagem");
                }
                    printf("\n");
                
            }
        } else if (strncmp(buf, "frota", 5) == 0) {
            if(buf[5] != '\0') {
                printf("Sintaxe: frota\n");
                pthread_mutex_unlock(&lock);
                return;
            }
            printf("--- Frota (%d/%d) ---\n", num_veiculos, max_veiculos);
            for(int i=0; i<num_veiculos; i++){
                if(veiculos[i].id_servico != -1) {
                    printf("- Veiculo PID %d no servico %d (%.2f kms, %d%%)\n", veiculos[i].pid_processo, veiculos[i].id_servico, veiculos[i].kms_atual, veiculos[i].percentagem_atual);
                }
            }
        } else if (sscanf(buf, "cancelar %d", &id_cancelar) == 1) {
            if(buf[9] != ' ') {
                printf("Sintaxe: cancelar <id>\n");
                pthread_mutex_unlock(&lock);
                return;

            }

            for(int i=0; i<num_users; i++) {
                PEDIDO_CLIENTE tmp;
                tmp.tipo_pedido = CANCELAR;
                tmp.pid_cliente = users_conectados[i].pid;
                sprintf(tmp.args[0], "%d", id_cancelar);
                RESPOSTA tmp_resposta;
                strcpy(tmp.username, users_conectados[i].username);
                cancelar(&tmp, &tmp_resposta);
            }

            for (int i = 0; i < num_veiculos; i++) {
                if (id_cancelar == 0 || veiculos[i].id_servico == id_cancelar) {
                    printf("[Admin] A enviar SIGUSR1 para veiculo PID %d (Servico %d).\n", veiculos[i].pid_processo, veiculos[i].id_servico);
                    kill(veiculos[i].pid_processo, SIGUSR1);
                }
            }

        } else if (strncmp(buf, "km", 2) == 0) {
            if(buf[2] != '\0') {
                printf("Sintaxe: km\n");
                pthread_mutex_unlock(&lock);
                return;
            }
            printf("Kms percorridos: %.2f\n", kms_percorridos);
        } else if (strncmp(buf, "hora", 4) == 0) {
            if(buf[4] != '\0') {
                printf("Sintaxe: hora\n");
                pthread_mutex_unlock(&lock);
                return;
            }
            printf("Tempo simulado atual: %ld\n", tempo_atual);
        } else if (strncmp(buf, "terminar", 8) == 0) {
            if(buf[8] != '\0') {
                printf("Sintaxe: terminar\n");
                pthread_mutex_unlock(&lock);
                return;
            }
            terminar_admin();
        } else {
            printf("Comando desconhecido (listar, utiliz, frota, cancelar, hora, terminar).\n");
        }

        pthread_mutex_unlock(&lock);
    }
}

void pedido_cliente(PEDIDO_CLIENTE *p, RESPOSTA *r) {
    int idx = -1;

    // encontrar o utilizador (se nao for um login)
    if (p->tipo_pedido != LOGIN) {
        for (int i = 0; i < num_users; i++) {
            if (users_conectados[i].pid == p->pid_cliente) {
                idx = i;
                break;
            }
        }
        if (idx == -1) {
            strcpy(r->mensagem, "[Erro] Utilizador nao conectado.");
            printf("[Controlador] [Erro] Utilizador PID %d nao conectado.\n", p->pid_cliente);
            r->status = -1;
            return;
        }
    }

    r->tipo_resposta = RESPOSTA_CONTROLADOR;
    r->dados[0] = '\0';

    switch (p->tipo_pedido) {
        case LOGIN: login(p, r); break;
        case LOGOUT: logout(idx, r); break;
        case AGENDAR: agendar(p, r); break;
        case CANCELAR: cancelar(p, r); break;
        case CONSULTAR: consultar(p, r); break;

        default:
            // nunca acontece ou pelo menos nao deve porque o cliente esta bem feito
            strcpy(r->mensagem, "[Erro] Tipo de pedido desconhecido.");
            printf("[Controlador] [Erro] Tipo de pedido desconhecido de PID %d.\n", p->pid_cliente);
            r->status = -1;
            break;
    }
}

void lancar_veiculo(ServicoAgendado servico) {
    int pipefd[2];
    pid_t pid;

    // pipe anonimo
    if (pipe(pipefd) < 0) {
        perror("Erro a criar pipe");
        return;
    }

    pid = fork(); // cria processo-filho
    if (pid < 0) {
        perror("Erro no fork");
        return;
    }

    if (pid == 0) { // filho
        
        close(pipefd[0]); // fecha leitura
        
        // redirecionar stdout para a ponta de escrita do pipe para o controlador apanhar
        dup2(pipefd[1], STDOUT_FILENO);
        
        close(pipefd[1]); // fecha o original depois do dup2

        //argumentos para o exec
        char fifo_cliente_str[100];
        char distancia_str[20];
        char local_str[100];
        
        sprintf(fifo_cliente_str, CLI_FIFO, servico.pid_cliente);
        sprintf(distancia_str, "%ld", servico.distancia);
        strcpy(local_str, servico.local);

        // executar o veiculo
        execlp("./veiculo", "./veiculo", fifo_cliente_str, distancia_str, local_str, NULL);
        
        // se o exec falhar
        perror("Erro no execlp");
        exit(1);

    } else {
        
        close(pipefd[1]); // fecha a ponta de escrita (só lê)

        int index = -1;
        for(int i=0; i < max_veiculos; i++) {
            if(veiculos[i].id_servico == -1) {
                index = i;
                break;
            }
        }

        if(index == -1) {
            printf("[Controlador] Erro: Nao ha espaco para mais veiculos ativos!\n");
            close(pipefd[0]);
            return;
        }

        // guardar o FD do pipe e o PID do veiculo
        veiculos[index].pid_processo = pid;
        veiculos[index].fd_pipe = pipefd[0];
        veiculos[index].id_servico = servico.id_servico;
        veiculos[index].pid_cliente = servico.pid_cliente;
        veiculos[index].kms_atual = 0;

        pthread_t t;
        
        pthread_create(&t, NULL, monitorizar_veiculos, &veiculos[index]);
        pthread_detach(t);

        num_veiculos++;
        
        printf("[Controlador] Veiculo %d (PID: %d) lançado para serviço %d.\n", num_veiculos, pid, servico.id_servico);
    }
}

void atualiza_tempo(int max_veiculos) {
    for (int i = 0; i < num_servicos; i++) {
        if (servicos[i].hora_inicio <= tempo_atual) {
            
            if(num_veiculos >= max_veiculos) {
                if (servicos[i].podelancar == 0) {
                    RESPOSTA r;
                    r.status = 0;
                    r.tipo_resposta = RESPOSTA_CONTROLADOR;
                    sprintf(r.mensagem, "Servico %d colocado em fila de espera devido a frota cheia.", servicos[i].id_servico);
                    char cli_fifo[100];
                    sprintf(cli_fifo, CLI_FIFO, servicos[i].pid_cliente);
                    int fd_cli = open(cli_fifo, O_WRONLY);
                    if (fd_cli != -1) {
                        write(fd_cli, &r, sizeof(r));
                        close(fd_cli);
                    }
                    printf("[Controlador] Frota cheia (%d/%d)! Servico %d colocado em fila de espera...\n", num_veiculos, max_veiculos, servicos[i].id_servico);
                    servicos[i].podelancar = 1;
                }
                continue;
            }

            if (servicos[i].podelancar == 1) {
                printf("[Controlador] Vaga libertada! A iniciar servico %d que estava em espera.\n", servicos[i].id_servico);
            } else {
                printf("[Controlador] A lancar servico %d! (Frota: %d/%d)\n", servicos[i].id_servico, num_veiculos+1, max_veiculos);
            }
            
            lancar_veiculo(servicos[i]);
            
            servicos[i] = servicos[num_servicos - 1];
            num_servicos--;
            i--;
        }
    }
}

void *monitorizar_veiculos(void *arg) {
    VeiculoAtivo *v = (VeiculoAtivo *)arg;
    char buffer[200];
    int n;
    int percentagem;
    float kms = 0;
    while ((n = read(v->fd_pipe, buffer, sizeof(buffer)-1)) > 0) {
        buffer[n] = '\0';

        pthread_mutex_lock(&lock);

        if(sscanf(buffer, "%d%% : %f", &percentagem, &kms) == 2){
            for(int j = 0; j<num_users; j++){
                if(users_conectados[j].pid == v->pid_cliente){
                    users_conectados[j].em_viagem = 1;
                    break;
                }
            }
            v->percentagem_atual = percentagem;
            v->kms_atual = kms; 
        }

        printf("[Telemetria PID %d] %s", v->pid_processo, buffer);

        pthread_mutex_unlock(&lock);
    }

    pthread_mutex_lock(&lock);

    printf("[Controlador] Veiculo PID %d terminou.\n", v->pid_processo);
    waitpid(v->pid_processo, NULL, 0);
    kms_percorridos += kms;

    for(int j=0; j<num_users; j++){
        if(users_conectados[j].pid == v->pid_cliente){
            users_conectados[j].em_viagem = 0;
            break;
        }
    }

    close(v->fd_pipe);
    v->id_servico = -1;
    num_veiculos--;

    pthread_mutex_unlock(&lock);
    pthread_exit(NULL);
}
void *processa_pedido_cliente_t(void *arg) {
    int fd_srv_fifo = *((int *)arg);
    PEDIDO_CLIENTE p;
    RESPOSTA r;
    int n;
    while (running) {
        n = read(fd_srv_fifo, &p, sizeof(p));
        if (n > 0) {
            pthread_mutex_lock(&lock);
            pedido_cliente(&p, &r);
            pthread_mutex_unlock(&lock);
            char cli_fifo[100];
            sprintf(cli_fifo, CLI_FIFO, p.pid_cliente);
            int fd_cli = open(cli_fifo, O_WRONLY); 
            if (fd_cli != -1) {
                write(fd_cli, &r, sizeof(r));
                close(fd_cli);
            }
        }
    }
    pthread_exit(NULL);
} 
void *comandos_admin_t(void *arg) {
    while (running) {
        comandos_admin();
    }
    pthread_exit(NULL);
}
void *temporizador_t(void *arg){
    while (running)
    {
        sleep(1);
        pthread_mutex_lock(&lock);
        tempo_atual++;
        atualiza_tempo(max_veiculos);
        pthread_mutex_unlock(&lock);
    }
    pthread_exit(NULL);
}

int main() {
    //verificar se ja existe um controlador
    if (access(SRV_FIFO, F_OK) == 0) {
        printf("Ja existe um controlador.\n");
        exit(1);
    }
    
    max_veiculos = getenv("NVEICULOS") ? atoi(getenv("NVEICULOS")) : MAX_VEICULOS; 

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = desligar; // sigaction precisa de 3 argumentos o handler n
    sa.sa_flags = 0;
    sigaction(SIGINT,&sa,NULL); // Ctrl+C
    sigaction(SIGTSTP,&sa,NULL); // Ctrl+Z
    sigaction(SIGTERM,&sa,NULL); // kill

    // Configurar FIFO Servidor
    if(access(SRV_FIFO, F_OK) == 0) unlink(SRV_FIFO);
    if(mkfifo(SRV_FIFO, 0640) == -1) { perror("Mkfifo"); exit(1); }
    
    int fd_srv = open(SRV_FIFO, O_RDWR);
    if(fd_srv == -1) { 
        perror("Open FIFO"); 
        exit(1);
    }

    printf("=== CONTROLADOR INICIADO ===\n");
    printf("Comandos admin: listar, utiliz, frota, cancelar <id>, hora, km, terminar\n");

    pthread_t t_cli, t_tempo;

    for(int i=0; i< max_veiculos; i++) {
        veiculos[i].id_servico = -1;
    }

    pthread_create(&t_cli, NULL, processa_pedido_cliente_t, &fd_srv);
    pthread_create(&t_admin, NULL, comandos_admin_t, NULL);
    pthread_create(&t_tempo, NULL, temporizador_t, NULL);

    pthread_join(t_admin, NULL);

    pthread_cancel(t_cli);
    pthread_cancel(t_tempo);

    pthread_join(t_cli, NULL);
    pthread_join(t_tempo, NULL);

    close(fd_srv);
    unlink(SRV_FIFO);

    printf("Controlador encerrado.\n");
    return 0;
}