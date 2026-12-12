# Sterownik szamba: montaż i konfiguracja

Szkic: [`firmware/esp32_szambo_controller/`](../firmware/esp32_szambo_controller/) (ESP-WROOM-32, czujnik ultradźwiękowy RCWL-1655).

- **Montaż:** głowica czujnika we włazie, ok. **30 cm nad poziomem 100 %** (minimum 20 cm, martwa strefa RCWL-1655). Przy
  montażu sprawdź surowe odczyty w konsoli (`zmierz`, potem `surowe`), czy echo od ścian włazu nie skraca odległości.
- **Konfiguracja w HA** (encje w sekcji „Konfiguracja” urządzenia, zapis w pamięci sterownika 10 s po ostatniej zmianie,
  #90): „Odległość czujnika od dna” (cm), „Poziom cieczy przy 100 %” (cm nad dnem), „Pojemność przy 100 %” (L),
  „Interwał pomiaru” (15–120 min, domyślnie 60). Po zmianie geometrii napełnienie i objętość przeliczają się od razu
  z ostatniego dobrego pomiaru.
- **Walidacja:** głowica musi być co najmniej 20 cm nad poziomem 100 % (odległość od dna − poziom 100 % ≥ 20). Zła wartość
  jest odrzucana, a pole w HA wraca do obecnej. Przy zmianie obu wymiarów najpierw wpisz ten, który zwiększa zapas
  (np. przy głębszym montażu najpierw odległość od dna).
- **Interwał a automatyzacje:** wyzwalacze w HA oparte na czasie trwania stanu (np. SMS o wywóz, #79: „powyżej progu przez
  1 h 30 min”) zakładają pomiar co 60 min. Przy innym interwale dopasuj czas trwania (ok. 1,5 × interwał), żeby wymagał
  dwóch kolejnych pomiarów.
- Diagnostyka pomiaru w HA: „Stan pomiaru” i „Problem sterownika” (`SENSOR_FAIL`). Liczby próbek i kolejnych błędów są
  w konsoli (`pomiar`) i w logu.
