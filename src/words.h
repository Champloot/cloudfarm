// words.h: the animals of the chain, each of a kind (its colour on the path)

enum { K_BEAST, K_BIRD, K_FISH, K_BUG, K_OTHER, NKINDS };

typedef struct { const char *word; int kind; } Animal;
static const Animal ANIMALS[] = {
    {"fox", K_BEAST}, {"deer", K_BEAST}, {"hare", K_BEAST}, {"wolf", K_BEAST}, {"bear", K_BEAST},
    {"boar", K_BEAST}, {"lynx", K_BEAST}, {"badger", K_BEAST}, {"otter", K_BEAST}, {"beaver", K_BEAST},
    {"squirrel", K_BEAST}, {"hedgehog", K_BEAST}, {"mole", K_BEAST}, {"weasel", K_BEAST}, {"ferret", K_BEAST},
    {"moose", K_BEAST}, {"elk", K_BEAST}, {"bison", K_BEAST}, {"raccoon", K_BEAST}, {"skunk", K_BEAST},
    {"rabbit", K_BEAST}, {"mouse", K_BEAST}, {"vole", K_BEAST}, {"shrew", K_BEAST}, {"marten", K_BEAST},
    {"mink", K_BEAST}, {"fawn", K_BEAST}, {"cub", K_BEAST}, {"lion", K_BEAST}, {"lamb", K_BEAST},
    {"cat", K_BEAST}, {"dog", K_BEAST},
    {"hawk", K_BIRD}, {"eagle", K_BIRD}, {"crow", K_BIRD}, {"raven", K_BIRD}, {"robin", K_BIRD},
    {"finch", K_BIRD}, {"wren", K_BIRD}, {"sparrow", K_BIRD}, {"magpie", K_BIRD}, {"jay", K_BIRD},
    {"thrush", K_BIRD}, {"cuckoo", K_BIRD}, {"pheasant", K_BIRD}, {"grouse", K_BIRD}, {"quail", K_BIRD},
    {"stork", K_BIRD}, {"heron", K_BIRD}, {"crane", K_BIRD}, {"swan", K_BIRD}, {"duck", K_BIRD},
    {"goose", K_BIRD}, {"owl", K_BIRD}, {"owlet", K_BIRD}, {"bird", K_BIRD},
    {"trout", K_FISH}, {"salmon", K_FISH}, {"pike", K_FISH}, {"carp", K_FISH}, {"eel", K_FISH},
    {"minnow", K_FISH}, {"catfish", K_FISH}, {"bream", K_FISH}, {"roach", K_FISH}, {"perch", K_FISH},
    {"ant", K_BUG}, {"bee", K_BUG}, {"wasp", K_BUG}, {"beetle", K_BUG}, {"moth", K_BUG},
    {"cricket", K_BUG}, {"grasshopper", K_BUG}, {"firefly", K_BUG}, {"spider", K_BUG}, {"snail", K_BUG},
    {"slug", K_BUG}, {"worm", K_BUG}, {"gnat", K_BUG}, {"fly", K_BUG}, {"ladybug", K_BUG},
    {"frog", K_OTHER}, {"toad", K_OTHER}, {"newt", K_OTHER}, {"lizard", K_OTHER}, {"snake", K_OTHER},
    {"viper", K_OTHER}, {"adder", K_OTHER}, {"tortoise", K_OTHER}, {"crayfish", K_OTHER}, {"crab", K_OTHER},
};
#define NANIMALS ((int)(sizeof ANIMALS / sizeof *ANIMALS))
