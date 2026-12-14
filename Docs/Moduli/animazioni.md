# Animazioni

> **Stato: assente.** La v0.1 le esclude. Il piano delle tappe le propone nella v0.6, con ozz-animation: modulo `anim`, import e skinning in M26; grafo, IK e ragdoll in M27 ([TODO.md](../../TODO.md)).

## Cosa dovrà fare

- **Animazione scheletrica:** scheletri e clip letti dal glTF, calcolo della posa e skinning sulla GPU.
- **Fusione:** passaggio morbido da un'animazione all'altra, per esempio dalla camminata alla corsa.
- **Oggetti animati:** porte, ascensori e simili, con le animazioni dei nodi del glTF.

## Cosa c'è già

Niente. Il caricamento glTF di M4 ignora scheletri e animazioni.

## Da decidere

In quale release entrano (la proposta è la v0.6) e quanto lavoro chiedono. Per un gioco con personaggi sono indispensabili; per esplorare una stanza no. Molto dipende dal tipo di gioco, in prima o in terza persona, da decidere entro la v0.5.
