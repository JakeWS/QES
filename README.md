
# Quick Environment Setup (QES)

## Forward

I'm making this project to do a couple things:

1. I'm bored between semesters. So I have a lot of time to kill.
2. Gives me a chance to practice modern C++. Monash has had me doing a lot of work in Python and I can feel my other programming skills deprecating.
3. I read somewhere that most software vulnerabilities have been found in like... the last couple years due to AI being just so darn good at finding them. So I think this'll be a genuinely handy and lightweight tool. I have not seen others that do exactly what I'm setting out to make so I'm being the change I want to see.

For now I'm going to make this a CLI tool, but assuming I'm still having fun with this I might use it as a practice run for expanding on Qt and UI design.

## What is QES

QES is a lightweight CLI tool built in C++23 dedicated to quickly set up environements. You can use these as the base of a web server, but the initial thought behind this was to create purposefully vulnerable environments to practice PoCs on. 

## Building Prereqs

You'll need:
- CMake 3.25+
- C++23 Compiler

Then run in the root folder:
1. Configure your compiler with "cmake -B build"
2. Build the exe with "cmake --build build --config Release"
3. This'll drop the executable in ~/build/Release/

## How to use QES

You'll need:
- Docker Desktop

Simple CLI program that allows you to quickly setup a few tech stacks in individual, but connected containers after a few menus. I chose the ones that are in high usage and made sense to me. They just pull the latest stable versions.

It also allows for manual mode with a few compatability checks so you're not installing NextJS if you chose Python. You'll be prompted for a folder name and the relevant files to run the Docker containers will be created in a new folder with that name, inside whichever folder you ran QES from. Compose them at that point

If you want to add software to the catalog, make sure you watch for little inconsistencies with the version numbering of nginx. Or Flask which was not on EoL.

## Future Work

There's a lot of smaller config details that can be fleshed out, but right now project files has a couple baseline configs. Will work on allowing for more config work in the manual menus.

## Responsible use

QES can create environments that are vulnerable on purpose. It is intended for authorized security testing, research and education only.

- Only test systems that you own or have explicit permission to test.
- Don't expose vulnerable environments to the internet or an untrusted network, and don't store real data in them.
- You are responsible for how you use QES and for following the laws that apply to you.

## License

QES is licensed under the [Apache License 2.0](LICENSE). It is provided "as is", without warranties of any kind. Software that QES downloads is covered by its own licenses.
