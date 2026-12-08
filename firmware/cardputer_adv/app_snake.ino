#include "common.h"
static void cell(int p, uint16_t color) {
  LCD.fillRect(p % 30 * 8, 15 + p / 30 * 8, 7, 7, color);
}
void appSnake() {
  std::vector<int> body = { 213, 212, 211 };
  int dx = 1, dy = 0, nx = 1, ny = 0, food = 220;
  uint32_t last = 0;
  header("Snake: ; . , /  arah");
  for (int p : body) cell(p, TFT_GREEN);
  cell(food, TFT_RED);
  while (true) {
    char c = readKey();
    if (c == K_ESC) return;
    if (c == ';' && !dy) { nx = 0; ny = -1; }
    if (c == '.' && !dy) { nx = 0; ny = 1; }
    if (c == ',' && !dx) { nx = -1; ny = 0; }
    if (c == '/' && !dx) { nx = 1; ny = 0; }
    if (millis() - last < 180) continue;
    last = millis();
    dx = nx; dy = ny;
    int x = body[0] % 30 + dx, y = body[0] / 30 + dy;
    int head = y * 30 + x;
    bool eat = head == food;
    if (!eat) { cell(body.back(), TFT_BLACK); body.pop_back(); }
    bool hit = x < 0 || x >= 30 || y < 0 || y >= 15;
    for (int p : body) hit |= p == head;
    if (hit) break;
    body.insert(body.begin(), head);
    cell(head, TFT_GREEN);
    if (eat) {
      bool used = true;
      while (used && body.size() < 450) {
        food = random(450);
        used = false;
        for (int p : body) used |= p == food;
      }
      cell(food, TFT_RED);
    }
  }
  message("Game over. Skor: " + String((int)body.size() - 3));
}
