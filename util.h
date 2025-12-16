#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <signal.h> 
#include <errno.h>
#include <stdlib.h> // para strtol
#include <sys/select.h> // usar apenas no cliente , ja que no controlador nao posso
#include <sys/wait.h> // waitpid()
#include <pthread.h>

//perguntar ao stor que bibliotecas posso deixar

#define SRV_FIFO "CONTROLADOR" 
#define CLI_FIFO "CLI_%d"
#define VEICULO_FIFO "VEICULO_%d"

// limites do enunciado
#define MAX_USERS 30
#define MAX_VEICULOS 10
#define MAX_CMD_ARGS 3

// pedidos do cliente
#define LOGIN 1
#define LOGOUT 2
#define AGENDAR 3
#define CANCELAR 4
#define CONSULTAR 5
#define ENTRAR 6
#define SAIR 7

// saber de quem esta a receber resposta
#define RESPOSTA_CONTROLADOR 10
#define RESPOSTA_VEICULO 11


typedef struct {
    int tipo_pedido; // LOGIN, LOGOUT, AGENDAR, CANCELAR, CONSULTAR
    int pid_cliente; 
    char username[50];
    char args[MAX_CMD_ARGS][20]; // argumentos do comando
} PEDIDO_CLIENTE;

typedef struct {
    int status; // -1 erro , 0 sucesso , 5 servidor a desligar
    char mensagem[200];
    int tipo_resposta; // RESPOSTA_CONTROLADOR ou RESPOSTA_VEICULO
    char dados[100]; // FIFO do veiculo ou outros dados
} RESPOSTA;

typedef struct {
    char username[50];
    int pid;
    int em_viagem; // 1 se estiver em viagem , 0 caso contrario
} UtilizadorConectado;

typedef struct {
    long hora_inicio;
    char local[100];
    long distancia;
    int pid_cliente;
    int id_servico;
    int podelancar; // se pode lancar apos estar em espera
} ServicoAgendado;

typedef struct {
    int pid_processo;
    int fd_pipe;
    int id_servico;
    int pid_cliente;
    float kms_atual;
    int percentagem_atual;
} VeiculoAtivo;