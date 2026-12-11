# PC simulator of the Pult screens: builds firmware/src/ui.cpp, db.cpp and kit.cpp against
# LovyanGFX for Linux and renders scenes from a real database to sim/out/*.ppm.
#   (cd ../firmware && pio run)          fetches LovyanGFX
#   make DB=<folder that holds pult/> && ./view.py
LGFX ?= ../firmware/.pio/libdeps/cardputer/LovyanGFX
KIT ?= ../firmware/src
DB ?= ../dist/sdcard
CXXFLAGS = -std=c++17 -O1 -g -ffunction-sections -fdata-sections -DLGFX_LINUX_FB -I$(LGFX)/src -I$(KIT) -I../firmware/src -w
LIBSRC = $(wildcard $(LGFX)/src/lgfx/v1/*.cpp)
LIBOBJ = $(patsubst $(LGFX)/src/lgfx/v1/%.cpp,build/lgfx_%.o,$(LIBSRC)) build/miniz.o build/pngle.o build/qrcode.o build/tjpgd.o build/qoi.o

all: build/sim build/irtest
	@mkdir -p out
	rm -f out/*.ppm
	./build/sim $(DB) out
	./build/irtest $(DB)/pult/remotes.dat

build/lgfx_%.o: $(LGFX)/src/lgfx/v1/%.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/%.o: $(LGFX)/src/lgfx/utility/lgfx_%.c
	@mkdir -p build
	$(CC) -O1 -w -I$(LGFX)/src -c $< -o $@

build/kit.o: $(KIT)/kit.cpp $(KIT)/kit.h $(KIT)/fonts.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/ui.o: ../firmware/src/ui.cpp ../firmware/src/ui.h ../firmware/src/icons_pult.h ../firmware/src/db.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/db.o: ../firmware/src/db.cpp ../firmware/src/db.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/ir.o: ../firmware/src/ir.cpp ../firmware/src/ir.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/main.o: main.cpp ../firmware/src/ui.h ../firmware/src/db.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/sim: build/main.o build/ui.o build/db.o build/ir.o build/kit.o $(LIBOBJ)
	$(CXX) -Wl,--gc-sections -o $@ $^ -lpthread

build/irtest: irtest.cpp build/ir.o build/db.o
	$(CXX) -std=c++17 -O1 -g -Wall -I../firmware/src irtest.cpp build/ir.o build/db.o -o $@

clean:
	rm -rf build out
