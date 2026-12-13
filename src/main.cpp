#include <simplegl/simplegl.hpp>

#include <SDL3/SDL_error.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <stdexcept>

constexpr int board_tiles = 8;

using namespace simplegl;

constexpr auto make_checkerboard()
{
	constexpr simplegl::Color light{226, 214, 177};
	constexpr simplegl::Color dark{93,   113, 70};
	std::array<simplegl::Color, board_tiles * board_tiles> pixels{};
	for (int row = 0; row < board_tiles; ++row)
	{
		for (int column = 0; column < board_tiles; ++column)
		{
			const std::size_t index = (std::size_t)(row * board_tiles + column);
			pixels[index] = (row + column) % 2 == 0 ? light : dark;
		}
	}

	return pixels;
}

void draw_board(simplegl::Renderer& renderer, const simplegl::Texture& board)
{
	renderer.begin({0, 255, 0});
	Size size = renderer.framebuffer_size();

	// Use whole framebuffer pixels per square to keep the edges crisp on resize.
	int available = std::min(size.width, size.height);
	int square_size = (available - available / 10) / board_tiles;
	int board_size = square_size * board_tiles;

	renderer.draw(board,
	{
		(float)((size.width - board_size) / 2),
		(float)((size.height - board_size) / 2),
		(float)(board_size),
		(float)(board_size),
	});

	renderer.end();
}

int main()
{
	simplegl::Renderer renderer({
		.title          = "Plastik Army",
		.size           = {800, 720},
		.batch_capacity = 1
	});
	
	constexpr auto pixels = make_checkerboard();
	const Texture board = renderer.create_texture({board_tiles, board_tiles}, pixels, simplegl::Filter::nearest);

	if (board)
		printf("UWU\n");

	draw_board(renderer, board);

	// The board is static, so sleep until the window needs attention.
	while (true)
	{
		SDL_Event event;

		bool redraw = false;
		do {
			switch (event.type)
			{
			case SDL_EVENT_QUIT:
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				return 0;
			case SDL_EVENT_KEY_DOWN:
				if (event.key.scancode == SDL_SCANCODE_ESCAPE) return 0;
				break;
			case SDL_EVENT_WINDOW_EXPOSED:
			case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
			case SDL_EVENT_WINDOW_RESTORED:
				redraw = true;
				break;
			}
		} while (renderer.poll_event(event));

		if (redraw)
			draw_board(renderer, board);
	}
}
