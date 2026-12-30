int user_main(int argc, char **argv)
{
    /* The VGA page is supervisor-only. */
    return *(volatile unsigned int *)0xb8000;
}
