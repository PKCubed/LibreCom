# Hub Development Quick Start

## 1. Laravel on your laptop

1. Install **PHP 8.5 and Composer 2** together using Laravel's `php.new` setup for your operating system. On Windows, use the PowerShell instructions. [Laravel's PHP and Composer setup](https://laravel.com/php/docs/13.x/installation#installing-php-and-the-laravel-cli)
2. Install **Node.js 26**, which includes npm for building the frontend. [Node.js downloads](https://nodejs.org/en/download)

If you already have one of the tools, you can install the other individually. [PHP 8.5 downloads](https://www.php.net/downloads.php?version=8.5) · [Composer downloads](https://getcomposer.org/download/)

Run `php -m` and check for `pdo_sqlite`, the PHP extension Laravel uses for SQLite. [PHP SQLite driver](https://www.php.net/manual/en/ref.pdo-sqlite.php)

Run these commands from the repository root. First-time setup installs dependencies, creates `.env` and the SQLite database, and builds the frontend.

```sh
cd software/hub/app
# First run only
composer run setup
php artisan serve
```

Open [the Laravel demo](http://127.0.0.1:8000/hello-world). The page should display `Hello from LibreCom!`. Run `php artisan test` from `software/hub/app` in another terminal or after stopping the server.

## 2. C++ on your laptop

On Windows, install MSYS2 and run this in its **UCRT64** terminal. [MSYS2 setup](https://www.msys2.org/)

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
```

On Debian or Ubuntu, including WSL, install the tools with `apt`. Use the same packages on Raspberry Pi OS Lite.

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build
```

From the repository root, build and test the C++ demo.

```sh
cd software/hub/cpp
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
./build/librecom-hub --hello
```

On Windows, run `./build/librecom-hub.exe --hello` for the last command. Expect two passing tests and `Hello from LibreCom Hub 0.1.0`.

## 3. SSH into the Raspberry Pi

1. Install Raspberry Pi OS Lite. In Raspberry Pi Imager, set the Pi's hostname, user, and network, then enable SSH under **Remote Access**. On an existing installation, run `sudo raspi-config` on the Pi and enable SSH under **Interface Options**. [Raspberry Pi OS Lite setup](https://www.raspberrypi.com/documentation/computers/getting-started.html#headless-remote-setup) · [Enable SSH](https://www.raspberrypi.com/documentation/computers/remote-access.html#enable-the-ssh-server)
2. On your laptop, add this entry to `~/.ssh/config` (`%USERPROFILE%\.ssh\config` for Windows OpenSSH). The filename is `config` with no extension. Replace the hostname and username with the ones you set on the Pi. Use the Pi's IP address if its `.local` hostname does not resolve.

   ```sshconfig
   Host librehub
       HostName librehub.local
       User your-pi-user
   ```

3. From your laptop on the same network, run `ssh librehub` to open a Pi terminal. On Windows, run the SSH and `scp` commands in PowerShell.

### Run the C++ demo on the Pi

From the repository root on your laptop, copy the C++ source to the Pi.

```sh
ssh librehub 'mkdir -p ~/librecom-cpp'
scp -r software/hub/cpp/CMakeLists.txt software/hub/cpp/src librehub:librecom-cpp/
ssh librehub
```

Once connected, install the Debian build tools from step 2. Run `cd ~/librecom-cpp`, then repeat the CMake, CTest, and Hello World commands from step 2 to build and test on the Pi.
