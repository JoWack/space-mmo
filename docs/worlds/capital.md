# The Capital

The plan for making one world worth standing on, the Capital first (Joe, 11 December 2026): ground, plants, water, sky
and wildlife. Every other world gets the same treatment after it, on a page of its own here.

**Claude's draft until Joe edits it or says otherwise.** The pictures it follows are Joe's:
`D:/Documents/SpaceMMOAssets/CapitalImages/CapitalVisualBoard.png`.

## The world itself

| | The board | The game, 11 December | Task |
|---|---|---|---|
| Sky | Blue, clouded, a day from dawn to night | Black everywhere, always | 212 |
| Ground | Green and stone, reading as Earth | One flat pale grey, no texture | 213 |
| Plants | Moderate; gardens among towers | None | 214 |
| Water | 68% of it | None outside Borlash's canals | 215 |
| Wildlife | Five creatures | None | 216–219 |

**The sky comes first.** It is the largest part of every picture, every other task is judged under its light, and it is
built once and does for all five worlds. Three of the four starting places are in near darkness today.

## Wildlife

Five creatures, modelled by Joe: `D:/Documents/SpaceMMOAssets/FBX/Capital/Creatures`.

### How creatures work

**Agreed by Joe on 12 December: "the creature rules are good".** As in New World and World of Warcraft, where the
two agree:

- **Zones.** A creature belongs to a zone: a place, a size, which creatures and how many. Zones are content, in `data/`,
  placed with the authoring tool. Nothing hostile inside Borlash's walls.
- **Roaming.** It wanders its zone. A **hostile** creature attacks anyone who comes near; a **neutral** one fights back,
  and so do its kind nearby; a **skittish** one flees.
- **The leash.** Chase one too far from its zone and it gives up, runs home and heals to full. A fight cannot be won by
  running, or dragged into the city.
- **Who it is angry at.** Whoever has hurt it most.
- **Attacks that can be read.** Every heavy attack has a wind-up to see, and a dodge roll at the right moment beats it.
- **Coming back.** A killed one returns to its zone some minutes later.

The game server owns all of it: a creature's place, health and temper are never in the database. Only what a kill pays
is. That rests on ADR-0018, so **no creature can hurt or be hurt until 204 and 205 are built**; zones, roaming, chasing
and the models do not have to wait for them.

There is no navigation mesh and cannot be, because the ground is a function and not a map. Creatures stand on the
height function with the players' own walk model, and steer round what is in the way, so zones go on open ground.

### The five

Health and damage are against ADR-0017: a player has 1,000 health and a first rifle does about 110 a second. "Kills
you in" is standing still and taking everything.

| Creature | Where | Temper | Health | Dies in | Kills you in |
|---|---|---|---|---|---|
| **Rooftop Predator** | Rocky rises and ruins outside the walls, in pairs | Hostile | 900 | 8 s | 14 s |
| **Canal Strider** | The waterside, herds of three to five | Neutral | 1,400 | 13 s | 17 s |
| **City Avian** | Circling the towers and domes, flocks of six | Skittish | 350 | 3 s | 25 s |
| **Pollinator Drone** | The Unity Gardens, swarms of four | Neutral | 250 each | 2 s each | 12 s, all four |
| **Verdant Soul** | The Unity Gardens' heart, one at a time | Neutral | 3,000 | 27 s | 9 s: bring a friend |

**Rooftop Predator**, the hunter.
- *Rake:* two quick claws.
- *Pounce:* it crouches for 0.8 s while its lights brighten, then leaps 10 m. Rolling aside leaves it open for a second.
- *Go dark:* below 40% health its lights go out; it is nearly invisible for 4 s and comes from behind.
- **Weak point:** the lit core in its chest, bare while it crouches.

**Canal Strider**, the armoured one.
- *Stomp:* a shockwave in front of it.
- *Water jet:* at range; slows whoever it hits.
- *Shell up:* for 3 s it shrugs off nearly everything from the front.
- **Weak point:** behind it, where the shell ends.

**City Avian**, mostly there to make the sky alive.
- *Dive:* a swoop from 15 m up. If it misses, it is on the ground for 2 s.
- *Shriek:* hit one and the flock comes.
- **Weak point:** none; it is hard enough to hit.

**Pollinator Drone**, the healer.
- *Sting:* a small bolt.
- *Pollen:* it mends any Drone or Verdant Soul it is near. Kill these first.
- *Overload:* dying, it bursts.
- **Weak point:** its wings. Shoot one and it drops.

**Verdant Soul**, the one to bring a friend for.
- *Roots:* the ground stirs under you for 1 s, then holds you for 2.
- *Charge:* head down, in a straight line.
- *Spores:* a cloud around it whenever somebody stays close.
- **Weak point:** its mushrooms. They grow back.

Drones and Verdant Souls share the Gardens on purpose: the healer and the heavy, so a pair of players has something to
decide.

### What they drop

**Decided by Joe on 11 December: New World's way.** The kill pays weapon XP, and the body is then something to gather
from, with the gathering skill. Never credits, and never finished gear, which would undercut every crafter. It keeps the
economy's rule that material is only ever made by gathering (`economy-design.md`), so that mining stays worth doing.
What each body gives, how long it stays to be gathered, and whether only the killer may gather it are still open, and
belong to task 218.

### What the models need

Each is about 1.5 million triangles, where a game creature is 10,000 to 20,000; a single mesh with no skeleton and no
animation. For each: a light copy with the detail baked into its textures, its real size, a skeleton, and eight or so
clips (stand, walk, run, three attacks, hurt, die).
