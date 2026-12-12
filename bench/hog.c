//  hog.c - CPU saturator for the priority-under-load demo.
//  Spins at the default scheduling priority; start two instances to
//  saturate the 2-vCPU guest.
#include <stdio.h>

int main (void)
{
    volatile unsigned long long x = 0;
    printf ("hog running\n");
    fflush (stdout);
    for (;;) {
        x++;
    }
    return 0;
}
