#include "util.h"

char fifo_nome[100] = ""; 
int fd_fifo = -1;
int fd_cliente = -1;
float kms_percorridos = 0;
int cancelado = 0;

void limpa() {

    if (fd_cliente != -1) {
        close(fd_cliente);
        fd_cliente = -1;
    }

    if (fd_fifo != -1) {
        close(fd_fifo);
        fd_fifo = -1;
    }

    if (fifo_nome[0] != '\0') {
        unlink(fifo_nome);
    }
}

void cancelar(int sig) {
    cancelado = 1;
}

int main(int argc, char *argv[]) {
    setbuf(stdout, NULL); 
    int n;
    char *fifo_cliente;
    float distancia;

    PEDIDO_CLIENTE p;
    RESPOSTA r;

    if (atexit(limpa) != 0) {
        perror("Erro ao registar funcao de limpeza");
        exit(1);
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = cancelar; // sigaction precisa de 3 argumentos o handler n
    sa.sa_flags = 0;
    sigaction(SIGUSR1,&sa,NULL);
    sigaction(SIGINT,&sa,NULL); // Ctrl+C
    sigaction(SIGTSTP,&sa,NULL); // Ctrl+Z
    sigaction(SIGTERM,&sa,NULL); // kill

    if(atexit(limpa) != 0) {
        exit(1);
    }

    // Validar argumentos
    if (argc != 4) {
        printf("[Veiculo] [Erro] Sintaxe: %s <fifo_cliente> <distancia> <destino>\n", argv[0]);
        exit(1);
    }
    
    fifo_cliente = argv[1];
    //distancia de str para float
    distancia = atof(argv[2]);
    
    if (distancia <= 0) {
        printf("[Veiculo] [Erro] Distancia invalida.\n");
        exit(2);
    }

    sprintf(fifo_nome, VEICULO_FIFO, getpid());

    if (mkfifo(fifo_nome, 0640) == -1) {
        perror("Erro a criar FIFO do veiculo");
        fifo_nome[0] = '\0'; // para a funcao de limpeza nao tentar apagar algo que nao existe 
        exit(3);
    }

    fd_fifo = open(fifo_nome, O_RDWR); 
    if (fd_fifo == -1) {
        perror("Erro a abrir FIFO do veiculo");
        exit(3);
    }

    fd_cliente = open(fifo_cliente, O_WRONLY);
    if (fd_cliente == -1) {
        perror("Nao foi possivel abrir FIFO do cliente");
        exit(4);
    }

    // Enviar mensagem de contacto
    r.status = 0;
    r.tipo_resposta = RESPOSTA_VEICULO;
    sprintf(r.mensagem, "Veiculo chegou a %s. Aguardo comando 'entrar'.", argv[3]);
    strcpy(r.dados, fifo_nome); 
    write(fd_cliente, &r, sizeof(r));

    // esperar pelo comando entrar
    n = read(fd_fifo, &p, sizeof(p));
    if (n <= 0 || p.tipo_pedido != ENTRAR) {
        printf("[Veiculo %d] Cliente nao entrou ou erro. A cancelar.\n", getpid());
        fflush(stdout);
        strcpy(r.mensagem, "Entrada cancelada.");
        r.dados[0] = '\0';
        write(fd_cliente, &r, sizeof(r));
        
        exit(5);
    }
    
    printf("[Veiculo %d] Cliente %s entrou (Destino: %s). A iniciar viagem.\n", getpid(), p.username, p.args[0]);
    fflush(stdout);

    r.status = 0;
    r.tipo_resposta = RESPOSTA_VEICULO;
    sprintf(r.mensagem, "Viagem iniciada para %s. Distancia: %.2f kms.", p.args[0], distancia);
    r.dados[0] = '\0';
    write(fd_cliente, &r, sizeof(r));

    fd_set read_fds;
    struct timeval timeout; //para ter um tempo do select
    int porcentagem = 10;

    float int_km = distancia / 10.0; //distancia a percorrer a cada 10% da viagem

    

    while (porcentagem <= 100 && !cancelado)
    {
        FD_ZERO(&read_fds);
        FD_SET(fd_fifo, &read_fds);

        timeout.tv_sec = (int)int_km;
        timeout.tv_usec = (int)((int_km - timeout.tv_sec) * 1000000);

        int res = select(fd_fifo + 1, &read_fds, NULL, NULL, &timeout);

        if(res < 0){
            if(errno == EINTR) continue;
            break;
        }

        if (res > 0)
        {
            if(FD_ISSET(fd_fifo, &read_fds)){
                n = read(fd_fifo, &p, sizeof(p));
                if ( n > 0 && p.tipo_pedido == SAIR)
                {
                    printf("[Veiculo %d] Cliente pediu para sair. A cancelar viagem.\n", getpid());
                    fflush(stdout);
                    strcpy(r.mensagem, "Viagem cancelada a pedido do cliente.");
                    r.dados[0] = '\0';
                    write(fd_cliente, &r, sizeof(r));
                    
                    exit(0);
                }
                
            } 
        } else {
            kms_percorridos += distancia / 10.0;

            printf("%d%% : %.2f kms percorridos\n", porcentagem, kms_percorridos);
            fflush(stdout);

            porcentagem += 10;
        }
        
    }

    if(cancelado){
        printf("[Veiculo %d] Viagem cancelada. A avisar cliente.\n", getpid());
        fflush(stdout);
        r.status = 1;
        r.tipo_resposta = RESPOSTA_VEICULO;
        strcpy(r.mensagem, "Viagem cancelada.");
        r.dados[0] = '\0';
        write(fd_cliente, &r, sizeof(r));
        
        exit(0);
    }
    
    printf("[Veiculo %d] Viagem terminada. A avisar cliente.\n", getpid());
    fflush(stdout);
    r.status = 0;
    r.tipo_resposta = RESPOSTA_VEICULO;
    strcpy(r.mensagem, "Viagem terminada. Obrigado!");
    r.dados[0] = '\0';
    write(fd_cliente, &r, sizeof(r));

    exit(0); 
}