---------------------------- MODULE Faults ----------------------------
EXTENDS Kernel

\* TLC replaces one implementation operator per run. The properties and
\* the remaining actions are identical to the positive check.
EarlyIRQ == phase \in {"Run", "Linked"}
IgnoreExit == queue[1 + (Index(current) % Len(queue))]
LeakTCB(resources) == resources
StaleCR3 == cr3
StaleESP0 == esp0
=======================================================================
