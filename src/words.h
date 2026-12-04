// Words for the trips: each place has its own things.
//   the forest: living things (beasts, birds, fish, insects)
//   the mine:   rocks and minerals
//   the swamp:  swamp plants
// Lower case, letters only.

static const char *const ANIMALS[] = {
    "fox", "deer", "hare", "wolf", "bear", "boar", "lynx", "badger", "otter", "beaver",
    "squirrel", "hedgehog", "mole", "weasel", "ferret", "moose", "elk", "bison", "raccoon",
    "skunk", "rabbit", "mouse", "vole", "shrew", "marten", "mink", "hawk", "eagle", "crow",
    "raven", "robin", "finch", "wren", "sparrow", "magpie", "jay", "thrush", "woodpecker",
    "cuckoo", "pheasant", "grouse", "quail", "stork", "heron", "crane", "swan", "duck", "goose",
    "trout", "salmon", "pike", "carp", "eel", "minnow", "catfish", "bream", "roach", "ant",
    "bee", "wasp", "beetle", "moth", "butterfly", "ladybug", "cricket", "grasshopper",
    "dragonfly", "firefly", "spider", "snail", "slug", "worm", "gnat", "frog", "toad", "newt",
    "lizard", "snake", "viper", "adder", "tortoise", "owlet", "fawn", "cub", "kit",
};
#define NANIMALS ((int)(sizeof ANIMALS / sizeof *ANIMALS))

static const char *const ROCKS[] = {
    "granite", "basalt", "marble", "quartz", "slate", "shale", "flint", "chalk", "limestone",
    "sandstone", "obsidian", "pumice", "gneiss", "schist", "jasper", "agate", "opal", "onyx",
    "jade", "ruby", "garnet", "topaz", "beryl", "mica", "feldspar", "gypsum", "talc", "pyrite",
    "galena", "cinnabar", "malachite", "azurite", "hematite", "magnetite", "coal", "graphite",
    "sulfur", "halite", "iron", "copper", "tin", "silver", "gold", "nickel", "zinc", "cobalt",
    "bauxite", "dolomite", "calcite", "fluorite", "tuff", "chert", "clay", "gravel", "amethyst",
    "emerald", "sapphire", "diamond",
};
#define NROCKS ((int)(sizeof ROCKS / sizeof *ROCKS))

static const char *const PLANTS[] = {
    "reed", "sedge", "rush", "cattail", "bulrush", "moss", "lichen", "fern", "lily", "lotus",
    "duckweed", "algae", "peat", "iris", "mint", "willow", "alder", "cress", "sundew",
    "bogbean", "horsetail", "mallow", "sorrel", "nettle", "pondweed", "watercress", "marigold",
    "arrowhead", "cotton", "sphagnum", "cranberry", "bilberry", "heather", "myrtle", "tansy",
    "valerian", "meadowsweet", "loosestrife", "hemlock", "spearwort",
};
#define NPLANTS ((int)(sizeof PLANTS / sizeof *PLANTS))
