void bzero(register char *addr, register unsigned count) {
    while (count--)
        *addr++ = 0;
}
