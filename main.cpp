#include <chrono>
#include <conio.h>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <fstream>
#include <regex>
#include <array>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

struct Point {
	int x;
	int y;
};

enum class Direction {
	Up,
	Down,
	Left,
	Right
};

enum class GameState {
	Start,
	Running,
	Paused,
	GameOver,
	Exit
};

constexpr int kWidth = 30;
constexpr int kHeight = 20;
constexpr int kInitialSpeedMs = 160;
constexpr int kMinSpeedMs = 70;
constexpr int kScreenWidth = 72;
constexpr int kScreenHeight = kHeight + 9;
const char* kHighScoreFile = "highscore.txt";
constexpr int kSaveSlotCount = 3;

struct SlotPreview {
	bool exists = false;
	int score = 0;
	int length = 0;
	std::string savedAt = "-";
};

class ConsoleDoubleBuffer {
public:
	ConsoleDoubleBuffer(int width, int height)
		: width_(width), height_(height), originalOut_(GetStdHandle(STD_OUTPUT_HANDLE)) {
		buffers_[0] = CreateConsoleScreenBuffer(
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			CONSOLE_TEXTMODE_BUFFER,
			nullptr);
		buffers_[1] = CreateConsoleScreenBuffer(
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			CONSOLE_TEXTMODE_BUFFER,
			nullptr);

		COORD size = {static_cast<SHORT>(width_), static_cast<SHORT>(height_)};
		SMALL_RECT rect = {0, 0, static_cast<SHORT>(width_ - 1), static_cast<SHORT>(height_ - 1)};

		for (HANDLE h : buffers_) {
			SetConsoleScreenBufferSize(h, size);
			SetConsoleWindowInfo(h, TRUE, &rect);

			CONSOLE_CURSOR_INFO cursor{};
			cursor.bVisible = FALSE;
			cursor.dwSize = 1;
			SetConsoleCursorInfo(h, &cursor);
		}

		frame_[0].resize(static_cast<size_t>(width_ * height_));
		frame_[1].resize(static_cast<size_t>(width_ * height_));

		SetConsoleActiveScreenBuffer(buffers_[frontIndex_]);
	}

	~ConsoleDoubleBuffer() {
		SetConsoleActiveScreenBuffer(originalOut_);
		CloseHandle(buffers_[0]);
		CloseHandle(buffers_[1]);
	}

	void Clear(WORD attr = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE) {
		auto& back = frame_[backIndex_];
		for (auto& cell : back) {
			cell.Char.AsciiChar = ' ';
			cell.Attributes = attr;
		}
	}

	void DrawChar(int x, int y, char ch, WORD attr) {
		if (x < 0 || x >= width_ || y < 0 || y >= height_) {
			return;
		}
		auto& back = frame_[backIndex_];
		auto idx = static_cast<size_t>(y * width_ + x);
		back[idx].Char.AsciiChar = ch;
		back[idx].Attributes = attr;
	}

	void DrawText(int x, int y, const std::string& text, WORD attr) {
		for (size_t i = 0; i < text.size(); ++i) {
			DrawChar(x + static_cast<int>(i), y, text[i], attr);
		}
	}

	void Present() {
		COORD bufSize = {static_cast<SHORT>(width_), static_cast<SHORT>(height_)};
		COORD bufCoord = {0, 0};
		SMALL_RECT rect = {0, 0, static_cast<SHORT>(width_ - 1), static_cast<SHORT>(height_ - 1)};

		WriteConsoleOutputA(buffers_[backIndex_], frame_[backIndex_].data(), bufSize, bufCoord, &rect);
		SetConsoleActiveScreenBuffer(buffers_[backIndex_]);

		frontIndex_ = backIndex_;
		backIndex_ = 1 - backIndex_;
	}

private:
	int width_;
	int height_;
	HANDLE originalOut_;
	HANDLE buffers_[2]{};
	std::vector<CHAR_INFO> frame_[2];
	int frontIndex_ = 0;
	int backIndex_ = 1;
};

bool IsOpposite(Direction a, Direction b) {
	return (a == Direction::Up && b == Direction::Down) ||
		   (a == Direction::Down && b == Direction::Up) ||
		   (a == Direction::Left && b == Direction::Right) ||
		   (a == Direction::Right && b == Direction::Left);
}

int DirectionToInt(Direction dir) {
	if (dir == Direction::Up) {
		return 0;
	}
	if (dir == Direction::Down) {
		return 1;
	}
	if (dir == Direction::Left) {
		return 2;
	}
	return 3;
}

bool IntToDirection(int value, Direction& dir) {
	if (value == 0) {
		dir = Direction::Up;
		return true;
	}
	if (value == 1) {
		dir = Direction::Down;
		return true;
	}
	if (value == 2) {
		dir = Direction::Left;
		return true;
	}
	if (value == 3) {
		dir = Direction::Right;
		return true;
	}
	return false;
}

std::string SaveFileForSlot(int slot) {
	return "save_slot" + std::to_string(slot) + ".json";
}

bool IsValidSlot(int slot) {
	return slot >= 1 && slot <= kSaveSlotCount;
}

std::string CurrentTimestampString() {
	std::time_t now = std::time(nullptr);
	std::tm localTm{};
	localtime_s(&localTm, &now);

	char buf[32]{};
	std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &localTm);
	return std::string(buf);
}

Point NextHead(const Point& head, Direction dir) {
	Point next = head;
	if (dir == Direction::Up) {
		--next.y;
	} else if (dir == Direction::Down) {
		++next.y;
	} else if (dir == Direction::Left) {
		--next.x;
	} else {
		++next.x;
	}
	return next;
}

bool OnSnake(const std::deque<Point>& snake, const Point& p) {
	for (const auto& s : snake) {
		if (s.x == p.x && s.y == p.y) {
			return true;
		}
	}
	return false;
}

Point GenerateFood(const std::deque<Point>& snake) {
	Point food{};
	do {
		food.x = std::rand() % kWidth;
		food.y = std::rand() % kHeight;
	} while (OnSnake(snake, food));
	return food;
}

int LoadHighScore() {
	std::ifstream input(kHighScoreFile);
	int highScore = 0;
	if (input >> highScore && highScore >= 0) {
		return highScore;
	}
	return 0;
}

void SaveHighScore(int highScore) {
	std::ofstream output(kHighScoreFile, std::ios::trunc);
	if (output) {
		output << highScore;
	}
}

bool SaveGameToSlot(
	int slot,
	const std::deque<Point>& snake,
	Direction dir,
	const Point& food,
	int score,
	int speedMs,
	int highScore) {
	if (!IsValidSlot(slot)) {
		return false;
	}

	std::ofstream output(SaveFileForSlot(slot), std::ios::trunc);
	if (!output) {
		return false;
	}

	output << "{\n";
	output << "  \"version\": 1,\n";
	output << "  \"score\": " << score << ",\n";
	output << "  \"highScore\": " << highScore << ",\n";
	output << "  \"speedMs\": " << speedMs << ",\n";
	output << "  \"direction\": " << DirectionToInt(dir) << ",\n";
	output << "  \"savedAt\": \"" << CurrentTimestampString() << "\",\n";
	output << "  \"food\": { \"x\": " << food.x << ", \"y\": " << food.y << " },\n";
	output << "  \"snake\": [\n";
	for (size_t i = 0; i < snake.size(); ++i) {
		output << "    { \"x\": " << snake[i].x << ", \"y\": " << snake[i].y << " }";
		if (i + 1 < snake.size()) {
			output << ",";
		}
		output << "\n";
	}
	output << "  ]\n";
	output << "}\n";

	return output.good();
}

bool ExtractIntField(const std::string& text, const std::string& key, int& outValue) {
	std::regex re("\\\"" + key + "\\\"\\s*:\\s*(-?\\d+)");
	std::smatch match;
	if (!std::regex_search(text, match, re)) {
		return false;
	}
	try {
		outValue = std::stoi(match[1].str());
	} catch (...) {
		return false;
	}
	return true;
}

bool ExtractFood(const std::string& text, Point& food) {
	std::regex re("\\\"food\\\"\\s*:\\s*\\{\\s*\\\"x\\\"\\s*:\\s*(-?\\d+)\\s*,\\s*\\\"y\\\"\\s*:\\s*(-?\\d+)\\s*\\}");
	std::smatch match;
	if (!std::regex_search(text, match, re)) {
		return false;
	}
	try {
		food.x = std::stoi(match[1].str());
		food.y = std::stoi(match[2].str());
	} catch (...) {
		return false;
	}
	return true;
}

bool ExtractSnake(const std::string& text, std::deque<Point>& outSnake) {
	const std::string marker = "\"snake\"";
	size_t markerPos = text.find(marker);
	if (markerPos == std::string::npos) {
		return false;
	}

	size_t openBracket = text.find('[', markerPos);
	if (openBracket == std::string::npos) {
		return false;
	}

	int depth = 0;
	size_t closeBracket = std::string::npos;
	for (size_t i = openBracket; i < text.size(); ++i) {
		if (text[i] == '[') {
			++depth;
		} else if (text[i] == ']') {
			--depth;
			if (depth == 0) {
				closeBracket = i;
				break;
			}
		}
	}

	if (closeBracket == std::string::npos || closeBracket <= openBracket) {
		return false;
	}

	std::string snakeBlock = text.substr(openBracket + 1, closeBracket - openBracket - 1);
	std::regex pointRe("\\{\\s*\\\"x\\\"\\s*:\\s*(-?\\d+)\\s*,\\s*\\\"y\\\"\\s*:\\s*(-?\\d+)\\s*\\}");

	outSnake.clear();
	for (std::sregex_iterator it(snakeBlock.begin(), snakeBlock.end(), pointRe), end; it != end; ++it) {
		Point p{};
		try {
			p.x = std::stoi((*it)[1].str());
			p.y = std::stoi((*it)[2].str());
		} catch (...) {
			return false;
		}
		outSnake.push_back(p);
	}

	return !outSnake.empty();
}

bool ExtractStringField(const std::string& text, const std::string& key, std::string& outValue) {
	std::regex re("\\\"" + key + "\\\"\\s*:\\s*\\\"([^\\\"]*)\\\"");
	std::smatch match;
	if (!std::regex_search(text, match, re)) {
		return false;
	}
	outValue = match[1].str();
	return true;
}

SlotPreview GetSlotPreview(int slot) {
	SlotPreview preview;
	if (!IsValidSlot(slot)) {
		return preview;
	}

	std::ifstream input(SaveFileForSlot(slot));
	if (!input) {
		return preview;
	}

	std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	int score = 0;
	if (!ExtractIntField(text, "score", score)) {
		return preview;
	}

	std::deque<Point> snake;
	if (!ExtractSnake(text, snake)) {
		return preview;
	}

	std::string savedAt = "-";
	ExtractStringField(text, "savedAt", savedAt);

	preview.exists = true;
	preview.score = score;
	preview.length = static_cast<int>(snake.size());
	preview.savedAt = savedAt;
	return preview;
}

bool LoadGameFromSlot(
	int slot,
	std::deque<Point>& snake,
	Direction& dir,
	Point& food,
	int& score,
	int& speedMs,
	int& highScore) {
	if (!IsValidSlot(slot)) {
		return false;
	}

	std::ifstream input(SaveFileForSlot(slot));
	if (!input) {
		return false;
	}

	std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	if (text.find("\"version\"") == std::string::npos) {
		return false;
	}

	int scoreValue = 0;
	int highScoreValue = 0;
	int speedValue = 0;
	int dirValue = 0;
	if (!ExtractIntField(text, "score", scoreValue) ||
		!ExtractIntField(text, "highScore", highScoreValue) ||
		!ExtractIntField(text, "speedMs", speedValue) ||
		!ExtractIntField(text, "direction", dirValue)) {
		return false;
	}

	Point loadedFood{};
	if (!ExtractFood(text, loadedFood)) {
		return false;
	}

	std::deque<Point> loadedSnake;
	if (!ExtractSnake(text, loadedSnake)) {
		return false;
	}
	if (loadedSnake.size() > static_cast<size_t>(kWidth * kHeight)) {
		return false;
	}

	Direction loadedDir = Direction::Right;
	if (!IntToDirection(dirValue, loadedDir)) {
		return false;
	}

	if (loadedFood.x < 0 || loadedFood.x >= kWidth || loadedFood.y < 0 || loadedFood.y >= kHeight) {
		return false;
	}

	for (const auto& p : loadedSnake) {
		if (p.x < 0 || p.x >= kWidth || p.y < 0 || p.y >= kHeight) {
			return false;
		}
	}

	for (size_t i = 0; i < loadedSnake.size(); ++i) {
		for (size_t j = i + 1; j < loadedSnake.size(); ++j) {
			const auto& s = loadedSnake[i];
			const auto& t = loadedSnake[j];
			if (s.x == t.x && s.y == t.y) {
				return false;
			}
		}
	}

	if (OnSnake(loadedSnake, loadedFood)) {
		return false;
	}

	if (scoreValue < 0 || highScoreValue < 0 || speedValue < kMinSpeedMs || speedValue > 1000) {
		return false;
	}

	snake = loadedSnake;
	dir = loadedDir;
	food = loadedFood;
	score = scoreValue;
	speedMs = speedValue;
	highScore = highScoreValue;
	if (score > highScore) {
		highScore = score;
	}

	SaveHighScore(highScore);
	return true;
}

int ReadKeyNonBlocking() {
	if (!_kbhit()) {
		return -1;
	}

	int ch = _getch();
	if (ch == 0 || ch == 224) {
		return 1000 + _getch();
	}
	return ch;
}

std::string StateName(GameState state) {
	if (state == GameState::Start) {
		return "Start";
	}
	if (state == GameState::Running) {
		return "Running";
	}
	if (state == GameState::Paused) {
		return "Paused";
	}
	if (state == GameState::GameOver) {
		return "GameOver";
	}
	return "Exit";
}

std::string ControlsText(GameState state) {
	if (state == GameState::Start) {
		return "N New | 1/2/3 Load Slot | Q Quit";
	}
	if (state == GameState::Running) {
		return "Move | P Pause | Z/X/C Save1-3 | 1/2/3 Load | Q";
	}
	if (state == GameState::Paused) {
		return "P Resume | Z/X/C Save1-3 | 1/2/3 Load | N New | Q";
	}
	if (state == GameState::GameOver) {
		return "R Restart | 1/2/3 Load Slot | Q Quit";
	}
	return "";
}

int SaveSlotByKey(int key) {
	if (key == 'z' || key == 'Z') {
		return 1;
	}
	if (key == 'x' || key == 'X') {
		return 2;
	}
	if (key == 'c' || key == 'C') {
		return 3;
	}
	return -1;
}

int LoadSlotByKey(int key) {
	if (key == '1') {
		return 1;
	}
	if (key == '2') {
		return 2;
	}
	if (key == '3') {
		return 3;
	}
	return -1;
}

void DrawFrame(
	ConsoleDoubleBuffer& renderer,
	const std::deque<Point>& snake,
	const Point& food,
	int score,
	int highScore,
	int speedMs,
	GameState state,
	const std::string& statusText,
	const std::array<SlotPreview, kSaveSlotCount>& slotPreviews) {
	renderer.Clear();

	const WORD borderColor = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
	const WORD foodColor = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
	const WORD headColor = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
	const WORD bodyColor = FOREGROUND_GREEN;
	const WORD textColor = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
	const WORD warnColor = FOREGROUND_RED | FOREGROUND_INTENSITY | FOREGROUND_GREEN;

	renderer.DrawChar(0, 0, '+', borderColor);
	renderer.DrawChar(kWidth + 1, 0, '+', borderColor);
	for (int x = 1; x <= kWidth; ++x) {
		renderer.DrawChar(x, 0, '-', borderColor);
	}

	for (int y = 1; y <= kHeight; ++y) {
		renderer.DrawChar(0, y, '|', borderColor);
		renderer.DrawChar(kWidth + 1, y, '|', borderColor);
	}

	renderer.DrawChar(0, kHeight + 1, '+', borderColor);
	renderer.DrawChar(kWidth + 1, kHeight + 1, '+', borderColor);
	for (int x = 1; x <= kWidth; ++x) {
		renderer.DrawChar(x, kHeight + 1, '-', borderColor);
	}

	for (size_t i = 0; i < snake.size(); ++i) {
		const Point& p = snake[i];
		const char ch = (i == 0) ? '@' : 'o';
		const WORD color = (i == 0) ? headColor : bodyColor;
		renderer.DrawChar(p.x + 1, p.y + 1, ch, color);
	}

	renderer.DrawChar(food.x + 1, food.y + 1, '*', foodColor);
	renderer.DrawText(
		0,
		kHeight + 3,
		"Score: " + std::to_string(score) + "   High: " + std::to_string(highScore) + "   Speed: " + std::to_string(speedMs) + "ms",
		textColor);
	renderer.DrawText(0, kHeight + 4, ControlsText(state), textColor);
	renderer.DrawText(0, kHeight + 5, "State: " + StateName(state) + " | " + statusText, warnColor);

	if (state == GameState::Start) {
		for (int i = 0; i < kSaveSlotCount; ++i) {
			const SlotPreview& p = slotPreviews[static_cast<size_t>(i)];
			std::string line = "Slot " + std::to_string(i + 1) + ": ";
			if (!p.exists) {
				line += "(empty)";
			} else {
				line += "Score=" + std::to_string(p.score) +
					" Len=" + std::to_string(p.length) +
					" Time=" + p.savedAt;
			}
			renderer.DrawText(0, kHeight + 6 + i, line, textColor);
		}
	}

	renderer.Present();
}

Direction TryApplyDirectionInput(Direction current, int keyCode) {
	Direction wanted = current;
	if (keyCode == 'w' || keyCode == 'W' || keyCode == 1072) {
		wanted = Direction::Up;
	} else if (keyCode == 's' || keyCode == 'S' || keyCode == 1080) {
		wanted = Direction::Down;
	} else if (keyCode == 'a' || keyCode == 'A' || keyCode == 1075) {
		wanted = Direction::Left;
	} else if (keyCode == 'd' || keyCode == 'D' || keyCode == 1077) {
		wanted = Direction::Right;
	}

	if (IsOpposite(current, wanted)) {
		return current;
	}
	return wanted;
}

bool IsWallCollision(const Point& next) {
	if (next.x < 0 || next.x >= kWidth || next.y < 0 || next.y >= kHeight) {
		return true;
	}
	return false;
}

bool IsSelfCollision(const std::deque<Point>& snake, const Point& next, bool willGrow) {
	const size_t checkSize = willGrow ? snake.size() : (snake.empty() ? 0 : snake.size() - 1);
	for (size_t i = 0; i < checkSize; ++i) {
		if (snake[i].x == next.x && snake[i].y == next.y) {
			return true;
		}
	}
	return false;
}

int main() {
	std::srand(static_cast<unsigned>(std::time(nullptr)));
	ConsoleDoubleBuffer renderer(kScreenWidth, kScreenHeight);
	int highScore = LoadHighScore();

	std::deque<Point> snake;
	Direction dir = Direction::Right;
	Point food{};
	int score = 0;
	int speedMs = kInitialSpeedMs;
	GameState state = GameState::Start;
	std::string statusText = "Press N to start or 1/2/3 to load slot.";

	auto ResetNewGame = [&]() {
		snake.clear();
		snake.push_front({kWidth / 2, kHeight / 2});
		snake.push_back({kWidth / 2 - 1, kHeight / 2});
		snake.push_back({kWidth / 2 - 2, kHeight / 2});
		dir = Direction::Right;
		food = GenerateFood(snake);
		score = 0;
		speedMs = kInitialSpeedMs;
	};

	ResetNewGame();
	std::array<SlotPreview, kSaveSlotCount> slotPreviews{};
	for (int i = 1; i <= kSaveSlotCount; ++i) {
		slotPreviews[static_cast<size_t>(i - 1)] = GetSlotPreview(i);
	}

	while (state != GameState::Exit) {
		DrawFrame(renderer, snake, food, score, highScore, speedMs, state, statusText, slotPreviews);
		int key = ReadKeyNonBlocking();
		int loadSlot = LoadSlotByKey(key);
		int saveSlot = SaveSlotByKey(key);

		if (state == GameState::Start) {
			if (key == 'n' || key == 'N') {
				ResetNewGame();
				state = GameState::Running;
				statusText = "Game started.";
			} else if (loadSlot != -1) {
				if (LoadGameFromSlot(loadSlot, snake, dir, food, score, speedMs, highScore)) {
					state = GameState::Running;
					statusText = "Loaded slot " + std::to_string(loadSlot) + ".";
				} else {
					statusText = "Load slot " + std::to_string(loadSlot) + " failed.";
				}
				for (int i = 1; i <= kSaveSlotCount; ++i) {
					slotPreviews[static_cast<size_t>(i - 1)] = GetSlotPreview(i);
				}
			} else if (key == 'q' || key == 'Q') {
				state = GameState::Exit;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(40));
			continue;
		}

		if (state == GameState::Paused) {
			if (key == 'p' || key == 'P') {
				state = GameState::Running;
				statusText = "Resumed.";
			} else if (saveSlot != -1) {
				statusText = SaveGameToSlot(saveSlot, snake, dir, food, score, speedMs, highScore)
					? "Saved to slot " + std::to_string(saveSlot) + "."
					: "Save slot " + std::to_string(saveSlot) + " failed.";
				for (int i = 1; i <= kSaveSlotCount; ++i) {
					slotPreviews[static_cast<size_t>(i - 1)] = GetSlotPreview(i);
				}
			} else if (loadSlot != -1) {
				if (LoadGameFromSlot(loadSlot, snake, dir, food, score, speedMs, highScore)) {
					state = GameState::Running;
					statusText = "Loaded slot " + std::to_string(loadSlot) + ".";
				} else {
					statusText = "Load slot " + std::to_string(loadSlot) + " failed.";
				}
			} else if (key == 'n' || key == 'N') {
				ResetNewGame();
				state = GameState::Running;
				statusText = "New game started.";
			} else if (key == 'q' || key == 'Q') {
				state = GameState::Exit;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(40));
			continue;
		}

		if (state == GameState::GameOver) {
			if (key == 'r' || key == 'R') {
				ResetNewGame();
				state = GameState::Running;
				statusText = "Restarted.";
			} else if (loadSlot != -1) {
				if (LoadGameFromSlot(loadSlot, snake, dir, food, score, speedMs, highScore)) {
					state = GameState::Running;
					statusText = "Loaded slot " + std::to_string(loadSlot) + ".";
				} else {
					statusText = "Load slot " + std::to_string(loadSlot) + " failed.";
				}
			} else if (key == 'q' || key == 'Q') {
				state = GameState::Exit;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(40));
			continue;
		}

		if (state == GameState::Running) {
			if (key != -1) {
				dir = TryApplyDirectionInput(dir, key);
				if (key == 'p' || key == 'P') {
					state = GameState::Paused;
					statusText = "Paused.";
					std::this_thread::sleep_for(std::chrono::milliseconds(40));
					continue;
				}
				if (saveSlot != -1) {
					statusText = SaveGameToSlot(saveSlot, snake, dir, food, score, speedMs, highScore)
						? "Saved to slot " + std::to_string(saveSlot) + "."
						: "Save slot " + std::to_string(saveSlot) + " failed.";
					for (int i = 1; i <= kSaveSlotCount; ++i) {
						slotPreviews[static_cast<size_t>(i - 1)] = GetSlotPreview(i);
					}
				}
				if (loadSlot != -1) {
					if (LoadGameFromSlot(loadSlot, snake, dir, food, score, speedMs, highScore)) {
						statusText = "Loaded slot " + std::to_string(loadSlot) + ".";
					} else {
						statusText = "Load slot " + std::to_string(loadSlot) + " failed.";
					}
				}
				if (key == 'q' || key == 'Q') {
					state = GameState::Exit;
					continue;
				}
			}

			Point next = NextHead(snake.front(), dir);
			bool willGrow = (next.x == food.x && next.y == food.y);

			if (IsWallCollision(next) || IsSelfCollision(snake, next, willGrow)) {
				if (score > highScore) {
					highScore = score;
					SaveHighScore(highScore);
				}
				state = GameState::GameOver;
				statusText = "Collision. Press R to restart or L to load.";
				std::this_thread::sleep_for(std::chrono::milliseconds(40));
				continue;
			}

			snake.push_front(next);
			if (willGrow) {
				score += 10;
				if (score > highScore) {
					highScore = score;
					SaveHighScore(highScore);
				}
				if (speedMs > kMinSpeedMs) {
					speedMs -= 4;
				}
				food = GenerateFood(snake);
			} else {
				snake.pop_back();
			}

			std::this_thread::sleep_for(std::chrono::milliseconds(speedMs));
		}
	}

	SaveHighScore(highScore);

	return 0;
}
