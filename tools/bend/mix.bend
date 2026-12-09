import Base

# Trial model of geomode.c's paint-mixing core (gm_composite slow path):
# shapes add their amount (saturating at 8) into the red/yellow/blue pots
# of every sub-pixel they cover, per their paint-primaries mask.
# plain: per sub-pixel, fold the shape list.
# fast:  per shape, sweep the sub-pixel list once (the C code walks the
#        cover mask's set bits; same additions, different traversal).
# main checks plain == fast on generated shape lists.
#
# Revision: no `match` on computed Bool in the hot helpers (Bend requires
# a parameter/pattern scrutinee).  Conditional addition is pure U32
# arithmetic: add = amt * bit01 * chan01, then sat8(acc + add).
# Note add_if's sat8(acc+0)=acc step relies on acc<=8, which holds here
# because every step saturates and both folds start at 0.

type Shape is Data:
  Mk{cover: U32, prim: U32, amt: U32}

def sat8(v: U32) -> U32:
  U32.min(v, 8)

def bit01(cover: U32, k: Nat) -> U32:
  Bool.to_u32(U32.is_ne(U32.and(cover, U32.shln(1, k)), 0))

def chan01(prim: U32, chan: U32) -> U32:
  Bool.to_u32(U32.is_ne(U32.and(prim, chan), 0))

def add_if(acc: U32, amt: U32, b01: U32, c01: U32) -> U32:
  sat8(U32.add(acc, U32.mul(amt, U32.mul(b01, c01))))

def add_ch_go(shapes: List<&2, Shape>, +k: Nat, +chan: U32, acc: U32) -> U32:
  match shapes:
    case Nil{}:
      acc
    case s <> t:
      match s:
        case Mk{cover, prim, amt}:
          add_ch_go(t, k, chan, add_if(acc, amt, bit01(cover, k), chan01(prim, chan)))

def plain_ch_go(+shapes: List<&2, Shape>, +chan: U32, ks: List<&2, Nat>) -> List<U32>:
  match ks:
    case Nil{}:
      Nil{}
    case k <> t:
      add_ch_go(shapes, k, chan, 0) <> plain_ch_go(shapes, chan, t)

def plain_ch(+shapes: List<&2, Shape>, +chan: U32) -> List<U32>:
  plain_ch_go(shapes, chan, List.range(16n))

def sweep(xs: List<U32>, +cover: U32, +prim: U32, +chan: U32, +amt: U32, +k: Nat) -> List<U32>:
  match xs:
    case Nil{}:
      Nil{}
    case x <> t:
      add_if(x, amt, bit01(cover, k), chan01(prim, chan)) <> sweep(t, cover, prim, chan, amt, Nat.add(k, 1n))

def zeros16(n: Nat) -> List<U32>:
  match n:
    case 0n:
      Nil{}
    case 1n+p:
      0 <> zeros16(p)

def fast_fold(shapes: List<&2, Shape>, +chan: U32, acc: List<U32>) -> List<U32>:
  match shapes:
    case Nil{}:
      acc
    case s <> t:
      match s:
        case Mk{cover, prim, amt}:
          fast_fold(t, chan, sweep(acc, cover, prim, chan, amt, 0n))

def fast_ch(+shapes: List<&2, Shape>, +chan: U32) -> List<U32>:
  fast_fold(shapes, chan, zeros16(16n))

def diff_list(a: List<U32>, b: List<U32>) -> U32:
  match a:
    case Nil{}:
      match b:
        case Nil{}:
          0
        case _ <> _:
          1
    case x <> t:
      match b:
        case Nil{}:
          1
        case y <> u:
          U32.add(Bool.to_u32(U32.is_ne(x, y)), diff_list(t, u))

def cell_bad(+shapes: List<&2, Shape>) -> U32:
  U32.add(U32.add(diff_list(plain_ch(shapes, 1), fast_ch(shapes, 1)),
    diff_list(plain_ch(shapes, 2), fast_ch(shapes, 2))),
    diff_list(plain_ch(shapes, 4), fast_ch(shapes, 4)))

def seed_bad(+shapes: List<&2, Shape>) -> U32:
  Bool.to_u32(U32.is_ne(cell_bad(shapes), 0))

def rnd(s: U32) -> U32:
  U32.add(U32.mul(s, 1664525), 1013904223)

def make_shape(s: U32) -> Shape:
  +a = rnd(s)
  +b = rnd(a)
  c = rnd(b)
  Mk{U32.and(a, 65535), U32.add(U32.and(U32.shrn(b, 8n), 7), 1), U32.and(U32.shrn(c, 16n), 15)}

def gen_shapes(n: Nat, +s: U32, acc: List<&2, Shape>) -> List<&2, Shape>:
  match n:
    case 0n:
      acc
    case 1n+p:
      gen_shapes(p, rnd(rnd(rnd(rnd(s)))), make_shape(s) <> acc)

def check_seeds(n: Nat, +s: U32, bad: U32) -> U32:
  match n:
    case 0n:
      bad
    case 1n+p:
      +shapes = gen_shapes(6n, s, Nil{})
      check_seeds(p, U32.add(s, 1), U32.add(bad, seed_bad(shapes)))

# Saturation associativity over Nat, proved (generalized over the cap n:
# the Succ step of Nat.min shrinks 8 to 7, so induction at fixed 8 stalls;
# induction on n and x with c arbitrary closes it).
law min_assoc_gen:
  for n: Nat
  for x: Nat
  for c: Nat
  {Nat.min(n, Nat.add(Nat.min(n, x), c)) == Nat.min(n, Nat.add(x, c)) : Nat}

def min_assoc_gen(n, x, c):
  match n x:
    case 0n _:
      {==}
    case 1n+np 0n:
      {==}
    case 1n+np 1n+xp:
      %min_assoc_gen(np, xp, c) : {1n+Nat.min(np, Nat.add(Nat.min(np, xp), c)) == 1n+_ : Nat}
      {==}

law sat8_assoc:
  for a: Nat
  for b: Nat
  for c: Nat
  {Nat.min(8n, Nat.add(Nat.min(8n, Nat.add(a, b)), c)) == Nat.min(8n, Nat.add(Nat.add(a, b), c)) : Nat}

def sat8_assoc(a, b, c):
  min_assoc_gen(8n, Nat.add(a, b), c)

def main() -> IO(Unit):
  do IO<Unit>:
    IO.print(U32.show(check_seeds(200n, 42, 0)))
    IO.print(" failures over 200 seeds x 3 channels\n")
