CC = gcc

TARGETS = clean cliente controlador veiculo clear

all: $(TARGETS)

cliente: cliente.c util.h
	$(CC) cliente.c -o cliente

controlador: controlador.c util.h
	$(CC) controlador.c -o controlador -pthread

veiculo: veiculo.c util.h
	$(CC) veiculo.c -o veiculo

clean:
	rm -f controlador cliente veiculo
	rm -f *.log
	rm -f CONTROLADOR
	rm -f CLI_*
	rm -f VEICULO_*

clear:
	clear