#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include "../include/command.h"
#include "../include/builtin.h"

// ======================= requirement 2.3 =======================
/**
 * @brief 
 * Redirect command's stdin and stdout to the specified file descriptor
 * If you want to implement ( < , > ), use "in_file" and "out_file" included the cmd_node structure
 * If you want to implement ( | ), use "in" and "out" included the cmd_node structure.
 *
 * @param p cmd_node structure
 * 
 */
void redirection(struct cmd_node *p){
    // p->in 不是0 代表 fork_cmd_node 已經將它設定為一個pipe的讀取端
    if (p->in != STDIN_FILENO) { // STDIN_FILENO == 0
        if (dup2(p->in, STDIN_FILENO) == -1) { //不要讀鍵盤 改讀上個程式的輸出
            perror("dup2 input pipe");
            exit(EXIT_FAILURE);
        }
        close(p->in); // dup2 後關閉舊的 fd
    }

    // p->out 不是1 代表是pipe的寫入端
    if (p->out != STDOUT_FILENO) { //STDOUT_FILENO == 1
        if (dup2(p->out, STDOUT_FILENO) == -1) { //讓pipe的輸出轉到下一個程式
            perror("dup2 output pipe");
            exit(EXIT_FAILURE);
        }
        close(p->out);
    }

    // 處理"<"
    if (p->in_file) {
        int infd = open(p->in_file, O_RDONLY); //open拿到一個ID
        if (infd == -1) {
            perror("open input file");
            exit(EXIT_FAILURE);
        }
        if (dup2(infd, STDIN_FILENO) == -1) { //dup2讓fd原本指向STDIN_FILENO(==0)變成指向infd
            perror("dup2 input file");
            exit(EXIT_FAILURE);
        }
        close(infd);
    }

    // 處理">"
    if (p->out_file) {
        // O_TRUNC: 若檔案存在則清空, O_CREAT: 若不存在則建立, 0644: 權限
        int outfd = open(p->out_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (outfd == -1) {
            perror("open output file");
            exit(EXIT_FAILURE);
        }
        if (dup2(outfd, STDOUT_FILENO) == -1) {
            perror("dup2 output file");
            exit(EXIT_FAILURE);
        }
        close(outfd);
    }
}
// ===============================================================

// ======================= requirement 2.2 =======================
/**
 * @brief 
 * Execute external command
 * The external command is mainly divided into the following two steps:
 * 1. Call "fork()" to create child process
 * 2. Call "execvp()" to execute the corresponding executable file
 * @param p cmd_node structure
 * @return int 
 * Return execution status
 */
int spawn_proc(struct cmd_node *p)
{
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return 1; // Fork failed, but shell continues
    }
    else if (pid == 0) {
        // Child Process
        redirection(p); // 執行重導向
        execvp(p->args[0], p->args);
        
        // 如果 execvp 返回，代表發生錯誤
        perror("execvp");
        exit(EXIT_FAILURE);
    }
    else {
        // Parent Process(do waitpid)
        int status;
        // 等待子行程結束
        waitpid(pid, &status, 0);
        return 1;
    }
}
// ===============================================================


// ======================= requirement 2.4 =======================
/**
 * @brief 
 * Use "pipe()" to create a communication bridge between processes
 * Call "spawn_proc()" in order according to the number of cmd_node
 * @param cmd Command structure  
 * @return int
 * Return execution status 
 */
int fork_cmd_node(struct cmd *cmd) //接管子，設定in out
{
    struct cmd_node *curr = cmd->head;
    int pipefd[2]; // [0]: read fd [1]: write fd
    int prev_read_fd = STDIN_FILENO; // 紀錄上一個管子的讀取端 (入口)

    while (curr) {
        curr->in = prev_read_fd;

        if (curr->next) {
            pipe(pipefd);
            curr->out = pipefd[1];
        } else {
            curr->out = STDOUT_FILENO;
        }

        spawn_proc(curr);

        // 後面都是parent做的
        // 父行程回收
        // spawn_proc 返回後，代表子行程已經結束，資料已經寫入 Pipe Buffer。
        if (curr->out != STDOUT_FILENO) close(curr->out);
        // 關閉上一個指令
        if (curr->in != STDIN_FILENO) close(curr->in);
        // 準備下一次迴圈
        if (curr->next != NULL) prev_read_fd = pipefd[0];

        curr = curr->next;
    }

    return 1;
}
// ===============================================================


void shell()
{
	while (1) {
		printf(">>> $ ");
		char *buffer = read_line();
		if (buffer == NULL)
			continue;

		struct cmd *cmd = split_line(buffer);
		
		int status = -1;
		// only a single command
		struct cmd_node *temp = cmd->head;
		
		if(temp->next == NULL){
			status = searchBuiltInCommand(temp);
			if (status != -1){
				int in = dup(STDIN_FILENO), out = dup(STDOUT_FILENO);
				if( in == -1 | out == -1)
					perror("dup");
				redirection(temp);
				status = execBuiltInCommand(status,temp);

				// recover shell stdin and stdout
				if (temp->in_file)  dup2(in, 0);
				if (temp->out_file){
					dup2(out, 1);
				}
				close(in);
				close(out);
			}
			else{
				//external command
				status = spawn_proc(cmd->head);
			}
		}
		// There are multiple commands ( | )
		else{
			
			status = fork_cmd_node(cmd);
		}
		// free space
		while (cmd->head) {
			
			struct cmd_node *temp = cmd->head;
      		cmd->head = cmd->head->next;
			free(temp->args);
   	    	free(temp);
   		}
		free(cmd);
		free(buffer);
		
		if (status == 0)
			break;
	}
}
