---
name: Wydanie
about: Ticket wydania (zakładany automatycznie przy utworzeniu gałęzi wydanie/*)
title: "Wydanie X"
labels: ["typ:wydanie"]
---

Ticket gałęzi `wydanie/X`. Zasady: `docs/ZASADY_PRACY.md`, „Zasady pracy” i „Przegląd zmian i architektura”.

## Tickety paczki
<!-- Numery ticketów z tego wydania; w PR do main każdy jako "Closes #..."
     Z backlogu przy otwieraniu wydania przeglądamy tylko tickety z etykietą codereview (docs/ZASADY_PRACY.md, „Gałąź wydania”). -->

## Ustalenia dotyczące wydania
<!-- Decyzje dotyczące całej paczki: wersje, kolejność wgrania, migracje, co testujemy na sprzęcie.
     Zatwierdzenie właściciela: zwykły komentarz w tym tickecie albo cytat z data przeniesiony z sesji. -->

## Przegląd
Uwagi recenzenta w jednym komentarzu w tym tickecie (rodzaj, plik i linia, status). Status przy uwadze aktualizuje autor
poprawki, edytując ten komentarz; recenzent przy kolejnym przeglądzie potwierdza zamknięcie uwag blokujących. Najwyżej dwie rundy (docs/ZASADY_PRACY.md, „Rundy”).

### Odłożone uwagi
<!-- Każda odłożona uwaga ma ticket w backlogu z etykietą codereview, zakładany przez autora poprawek. Bez tego PR do main nie jest gotowy.
     Format: "- D-5 (przegląd z RRRR-MM-DD): #NN" -->

## Test na sprzęcie
<!-- Co sprawdzić po wgraniu i wynik (data, sterownik). Scalenie do main dopiero po tym teście. -->
