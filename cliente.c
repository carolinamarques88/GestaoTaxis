#include "util.h"

int running = 1; // para o loop
int aguarda_sair = 0;
int em_viagem = 0;
int conf_srv = 0;
int carro_atribuido = 0;

void desligar(int sig) {
    printf("Sinal %d recebido. A encerrar...\n", sig);
    if(em_viagem) {
        printf("A aguardar veiculo para terminar.\n");
        aguarda_sair = 1;
        return;
    } else {
        running = 0;
    }

}

// devolve 1 se for para continuar, 0 se for para sair ("terminar")
int comando_utilizador(char *cmd_line, int fd_servidor, int fd_veiculo, int pid, char* username) {
    
    PEDIDO_CLIENTE p;

    // dados base do pedido
    p.pid_cliente = pid;
    strcpy(p.username, username);
    memset(p.args, 0, sizeof(p.args)); // Limpa os args

    char *endptr; // ponteiro para verificar a conversao

    if (strncmp(cmd_line, "agendar", 7) == 0) {
        p.tipo_pedido = AGENDAR;
        //verificar se tem os 3 argumentos e se validalos
        
        int num_args = sscanf(cmd_line, "agendar %s %s %s", p.args[0], p.args[1], p.args[2]);

        if (num_args != 3 || cmd_line[7] != ' ') {
            printf("[Erro] Sintaxe: agendar <hora> <local> <distancia>\n");
            return 1;
        }


        long hora = strtol(p.args[0], &endptr, 10); // se meter 10a o ponteiro vai apontar para o 'a' , se meter 10 ele aponta para \n
        if (*endptr != '\0' || hora < 0) {\
            printf("[Erro] Hora tem de ser um numero inteiro positivo.\n");
            return 1;
        }

        long distancia = strtol(p.args[2], &endptr, 10);
        if (*endptr != '\0' || distancia <= 0) {
            printf("[Erro] Distancia tem de ser um numero inteiro positivo.\n");
            return 1;
        }

        write(fd_servidor, &p, sizeof(p));
        
    } else if (strncmp(cmd_line, "cancelar", 8) == 0) {
        p.tipo_pedido = CANCELAR;
        int num_args = sscanf(cmd_line, "cancelar %s", p.args[0]);

        if (num_args != 1 || cmd_line[8] != ' ') {
            printf("[Erro] Sintaxe: cancelar <id>\n");
            return 1;
        }
        long id = strtol(p.args[0], &endptr, 10);

        if (*endptr != '\0' || id < 0) {
            printf("[Erro] ID tem de ser um numero inteiro positivo (zero incluido).\n");
            return 1;
        }

        write(fd_servidor, &p, sizeof(p));

    } else if (strncmp(cmd_line, "consultar", 9) == 0) {
        p.tipo_pedido = CONSULTAR;
        write(fd_servidor, &p, sizeof(p));
    } else if (strncmp(cmd_line, "entrar", 6) == 0) {
        p.tipo_pedido = ENTRAR;
        int num_args = sscanf(cmd_line, "entrar %s", p.args[0]);

        if (num_args != 1 || cmd_line[6] != ' ') {
            printf("[Erro] Sintaxe: entrar <destino>\n");
            return 1;
        }

        write(fd_veiculo, &p, sizeof(p));

    } else if (strncmp(cmd_line, "sair", 4) == 0) {
        p.tipo_pedido = SAIR;

        write(fd_veiculo, &p, sizeof(p));

    } else if (strncmp(cmd_line, "terminar", 8) == 0) {

        if(em_viagem) {
            printf("A aguardar veiculo para terminar.\n");
            aguarda_sair = 1;
            return 1;
        }

        p.tipo_pedido = LOGOUT;

        write(fd_servidor, &p, sizeof(p));
        return 2;
        
    } else if (strlen(cmd_line) > 0) {
        printf("Comando desconhecido.\n");
        return 1; 
    } else {
        return 1;
    }
    
    return 1;
}


int main(int argc, char *argv[]) {
    int fd_servidor, fd_resposta, n;
    PEDIDO_CLIENTE p;
    RESPOSTA r;
    char cli_fifo[100];
    char cmd_buffer[200];

    int fd_veiculo = -1;
    fd_set read_fds;
    int max_fd;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = desligar; // sigaction precisa de 3 argumentos o handler n
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT,&sa,NULL); // Ctrl+C
    sigaction(SIGTSTP,&sa,NULL); // Ctrl+Z
    sigaction(SIGTERM,&sa,NULL); // kill

    if (argc != 2) {
        printf("[Erro] Sintaxe: %s <username>\n", argv[0]);
        exit(1);
    }

    if (access(SRV_FIFO, F_OK) != 0) {
        printf("[Erro] Controlador nao existe.\n");
        exit(2);
    }
    
    fd_servidor = open(SRV_FIFO, O_WRONLY);

    // FIFO privado ---
    p.pid_cliente = getpid();
    sprintf(cli_fifo, CLI_FIFO, p.pid_cliente);
    mkfifo(cli_fifo, 0640);
    
    fd_resposta = open(cli_fifo, O_RDWR);
    if(fd_resposta == -1) {
        perror("[Erro] criar/abrir FIFO do cliente");
        unlink(cli_fifo);
        exit(3);
    }
    
    // LOGIN
    p.tipo_pedido = LOGIN;
    strcpy(p.username, argv[1]);
    
    printf("A tentar login como '%s'...\n", argv[1]);
    write(fd_servidor, &p, sizeof(p));
    
    // espera pela resposta do controlador
    n = read(fd_resposta, &r, sizeof(r));
    
    if (n <= 0 || r.status == -1) {
        printf("[Erro] %s\n", r.mensagem);
        close(fd_resposta);
        unlink(cli_fifo);
        close(fd_servidor);
        exit(4);
    }
    
    printf("%s\n", r.mensagem);

    printf("> ");
    fflush(stdout);

    while (running) {
        FD_ZERO(&read_fds);
        FD_SET(STDIN_FILENO, &read_fds); // monitoriza o teclado
        FD_SET(fd_resposta, &read_fds); // monitoriza o FIFO de respostas
        
        max_fd = fd_resposta;

        if (select(max_fd + 1, &read_fds, NULL, NULL, NULL) < 0) {
            if (errno == EINTR) continue;
            perror("Erro no select");
            break;
        }

        // se captou alguma cena no teclado
        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            // le o comando
            if (fgets(cmd_buffer, 199, stdin) == NULL) {
                if (errno == EINTR) {
                    clearerr(stdin);
                    strcpy(cmd_buffer, "terminar");
                    errno = 0;
                } else {
                    strcpy(cmd_buffer, "terminar");
                }
            } else {
                cmd_buffer[strcspn(cmd_buffer, "\n")] = 0;
            }
            
            // chama funcao mas com fd_veiculo

            if(!aguarda_sair && !conf_srv){
                int res = comando_utilizador(cmd_buffer, fd_servidor, fd_veiculo, p.pid_cliente, argv[1]);
                if(res == 0) {
                    running = 0;
                } else if (res == 2) {
                    conf_srv = 1;
                }
            }

            if (running) {
                printf("> ");
                fflush(stdout);
            }
        }

        // se captou alguma cena no FIFO de Resposta
        if (FD_ISSET(fd_resposta, &read_fds)) {
            n = read(fd_resposta, &r, sizeof(r));
            if (n <= 0) {
                printf("\n[Erro] O controlador desligou-se.\n");
                running = 0;
                break;
            }

            if(r.status == 5) {
                running = 0;
                close(fd_resposta);
                unlink(cli_fifo);
                close(fd_servidor);
                break;
            }

            printf("\r[%s] %s\n> ", (r.tipo_resposta == RESPOSTA_VEICULO ? "Veiculo" : "Controlador"), r.mensagem);

            if (r.tipo_resposta == RESPOSTA_VEICULO) {
                if (strlen(r.dados) > 0) {
                    if (fd_veiculo != -1) close(fd_veiculo);
                    fd_veiculo = open(r.dados, O_WRONLY);
                }

                if (strstr(r.mensagem, "iniciada") != NULL) {
                    em_viagem = 1;
                }
                
                if (strstr(r.mensagem, "terminada") != NULL || strstr(r.mensagem, "cancelada") != NULL) {
                    em_viagem = 0;
                    if (fd_veiculo != -1) { close(fd_veiculo); fd_veiculo = -1; }

                    if (aguarda_sair) {
                        sleep(1);
                        printf("Viagem concluiu. A enviar pedido de terminar...\n");
                        p.tipo_pedido = LOGOUT;
                        write(fd_servidor, &p, sizeof(p));
                        conf_srv = 1;
                    }
                }
            }

            if (conf_srv && r.tipo_resposta == RESPOSTA_CONTROLADOR) {
                if (r.status == 0) { 
                    running = 0;
                } else {
                    conf_srv = 0;
                    aguarda_sair = 0;
                }
            }

            // se foi um veiculo a enviar, guarda o FD dele
            if (r.tipo_resposta == RESPOSTA_VEICULO && strlen(r.dados) > 0) {
                if (fd_veiculo != -1) close(fd_veiculo); // fecha antigo
                fd_veiculo = open(r.dados, O_WRONLY);
                if (fd_veiculo == -1) {
                    printf("Erro a abrir FIFO do veiculo");
                }
            }
            
            // se a mensagem do veiculo diz que acabou a viagem
            if (r.tipo_resposta == RESPOSTA_VEICULO && strstr(r.mensagem, "terminada") != NULL) {
                close(fd_veiculo);
                fd_veiculo = -1;
            }

            fflush(stdout);
        }
    }
    if(!conf_srv && !aguarda_sair) {
        //fazer um pedido como se o utilizador tivesse escrito terminar
        p.tipo_pedido = LOGOUT;
        write(fd_servidor, &p, sizeof(p));
    }
    printf("A terminar...\n");

    if (fd_veiculo != -1) close(fd_veiculo);
    close(fd_resposta);
    unlink(cli_fifo);
    close(fd_servidor);
    exit(0);
}