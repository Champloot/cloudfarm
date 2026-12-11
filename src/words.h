// words.h: the animals of the chain. Few, well known, easy to tell apart (and
// to draw); none is the start of another, so every word ends by itself.

enum { K_BEAST, K_BIRD, K_FISH, K_BUG, K_OTHER, NKINDS };

typedef struct { const char *word; int kind; } Animal;
static const Animal ANIMALS[] = {
    {"fox", K_BEAST}, {"wolf", K_BEAST}, {"bear", K_BEAST}, {"hare", K_BEAST}, {"cat", K_BEAST}, {"mouse", K_BEAST},
    {"crow", K_BIRD}, {"owl", K_BIRD}, {"swan", K_BIRD}, {"duck", K_BIRD},
    {"pike", K_FISH}, {"carp", K_FISH},
    {"frog", K_OTHER}, {"tortoise", K_OTHER}, {"bee", K_BUG}, {"crayfish", K_OTHER},
};
#define NANIMALS ((int)(sizeof ANIMALS / sizeof *ANIMALS))
