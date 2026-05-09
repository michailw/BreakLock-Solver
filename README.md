# BreakLock Solver (C++20, Asio standalone)

## Opis zadania

Zadanie rozwiązuje problem opisany pod adresem https://w-wieczorek.github.io/cpp1-2/projekt5/

## Opis algorytmu

Program rozwiązuje zagadkę BreakLock w dwóch etapach.
Zamiast zgadywać pełną permutację od razu, najpierw ustala **zbiór właściwych liczb**,
a dopiero potem ich **pozycje**.
Ten podział znacząco zmniejsza przestrzeń przeszukiwania i pozwala szybko rozwiązywać planszę `7x7`.

### 1) Etap członkostwa (na podstawie `hits`)

- Każda próba `TRY` traktowana jest jako równanie:
  - znamy maskę bitową liczb użytych w próbie,
  - znamy wynik `hits` (ile elementów tej maski należy do sekretu).
- Solver buduje układ takich równań i szuka binarnego wektora (czy dana liczba należy do sekretu), który:
  - ma dokładnie `n` jedynek (`LENGTH = n`),
  - spełnia wszystkie wartości `hits`.
- Do rozwiązania użyty jest DFS z mocnym przycinaniem:
  - sprawdzane są warunki konieczne dla każdego równania (`minimum/maximum` możliwych trafień),
  - przeszukiwane zmienne są porządkowane według częstotliwości występowania w równaniach (najbardziej informacyjne najpierw),
  - przerywanie po znalezieniu więcej niż jednego rozwiązania (detekcja jednoznaczności).

Efektem etapu jest dokładny zbiór `n` liczb sekretu (bez pozycji).

### 2) Etap pozycjonowania (na podstawie `exact`)

- Dla każdej liczby ze znalezionego zbioru tworzona jest próba sondująca:
  - badana liczba jest wstawiana na wybraną pozycję,
  - pozostałe pola są wypełniane liczbami pewnie nie należącymi do sekretu.
- W takiej próbie:
  - `hits` zawsze wynosi `1` (albo `0`), ale najważniejsze jest `exact`,
  - `exact = 1` oznacza, że badana liczba stoi na poprawnej pozycji.
- Po kolei eliminowane są zajęte pozycje; ostatnia liczba trafia na ostatnie wolne miejsce.

Na końcu program wysyła finalne `TRY` z pełnym wzorem.

## Dlaczego to działa szybko

- Najdroższy kombinatorycznie fragment (`7` z `49`) jest rozwiązany jako problem spełniania warunków z silnym odcinaniem gałęzi, które nie mogą prowadzić do poprawnego wyniku.
- Zamiast przeszukiwać wszystkie permutacje od początku, kolejność odtwarzana jest osobno przez tanie testy pozycyjne.
- Komunikacja jest lekka (prosty protokół liniowy TCP), a implementacja używa `asio::read_until(..., '\n')` i pojedynczego połączenia.

## Komunikacja sieciowa

Program działa jako klient TCP:

1. Łączy się z serwerem (`host`, `port`).
2. Odczytuje nagłówek sesji (`HELLO`, `BOARD`, `LENGTH`, `NUMBERS`, `DISTINCT`).
3. Wysyła kolejne komendy `TRY ...`.
4. Odczytuje `RESULT hits exact` lub `SOLVED attempts`.
5. Kończy sesję przez `QUIT`.

## Kompilacja

### Wymagania

- Kompilator z obsługą C++20 (`clang++` lub `g++`)
- CMake
- Asio standalone (`asio.hpp`) dostępne w ścieżce include

Przykład instalacji na macOS (Homebrew):

```bash
brew install cmake asio
```

### Budowanie przez CMake (presety)

```bash
cmake --preset default
cmake --build --preset default
```

Wersja zoptymalizowana:

```bash
cmake --preset release
cmake --build --preset release
```

Po kompilacji binarka `breaklock_client` jest kopiowana do katalogu głównego projektu.

### Budowanie bez CMake (alternatywnie)

```bash
clang++ -std=c++20 -O3 -Wall -Wextra -pedantic -I/opt/homebrew/include main.cpp -o breaklock_client
```

## Uruchomienie

```bash
./breaklock_client 127.0.0.1 9000
```

Argumenty:

- `host` - adres serwera,
- `port` - port TCP serwera.
