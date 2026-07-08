#include <stdio.h>
#include <stdint.h>
typedef int32_t T;
/* DPU kernel axpy (copied verbatim from task2/dpu/task.c) */
static void axpy(T *bufferY, T *bufferX, T alpha, unsigned int l_size) {
    for (unsigned int i = 0; i < l_size; i++) bufferY[i] += alpha * bufferX[i];
}
/* Host reference (copied from task2/host/app.c) */
static void axpy_host(T* A, T* B, T alpha, unsigned int n) {
    for (unsigned int i = 0; i < n; i++) B[i] = alpha * A[i] + B[i];
}
int main(void){
    enum { N = 1000 };
    T X[N], Yd[N], Yh[N]; T alpha = 3;
    for (int i=0;i<N;i++){ X[i]=i*7-3; Yd[i]=Yh[i]=i*2+1; }
    /* simulate DPU processing in BLOCK-sized chunks like the real kernel */
    unsigned BLOCK=64;
    for (unsigned b=0;b<N;b+=BLOCK){ unsigned l=(b+BLOCK>N)?(N-b):BLOCK; axpy(&Yd[b],&X[b],alpha,l); }
    axpy_host(X,Yh,alpha,N);
    int ok=1; for(int i=0;i<N;i++) if(Yd[i]!=Yh[i]){ok=0;printf("MISMATCH i=%d dpu=%d host=%d\n",i,Yd[i],Yh[i]);break;}
    printf("AXPY DPU-kernel vs host reference over %d elems (blocked): %s\n", N, ok?"MATCH (verified)":"FAIL");
    return ok?0:1;
}
