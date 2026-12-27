// Les mots de Doodle Duo : des choses de tous les jours, faciles à dessiner. Une liste en anglais, une en
// français (pas la traduction l'une de l'autre, mot pour mot).

#include "doodle.h"

const char *const doodle_english[] = {
    "apple", "banana", "pear", "cherry", "grapes", "lemon", "carrot", "pumpkin", "mushroom", "egg",
    "bread", "cheese", "pizza", "cake", "cookie", "ice cream", "sandwich", "hot dog", "lollipop", "donut",
    "cup", "teapot", "bottle", "glass", "fork", "spoon", "knife", "plate", "bowl", "pan",
    "house", "door", "window", "roof", "chimney", "fence", "ladder", "stairs", "bridge", "tower",
    "castle", "tent", "igloo", "lighthouse", "windmill", "church", "school", "shop", "barn", "well",
    "car", "bus", "train", "bike", "plane", "boat", "rocket", "truck", "tractor", "helicopter",
    "sailboat", "submarine", "scooter", "skateboard", "wheel", "anchor", "parachute", "balloon", "kite", "canoe",
    "cat", "dog", "fish", "bird", "horse", "cow", "pig", "sheep", "duck", "chicken",
    "rabbit", "mouse", "snake", "frog", "turtle", "snail", "spider", "bee", "butterfly", "ladybug",
    "elephant", "giraffe", "lion", "monkey", "penguin", "whale", "shark", "octopus", "crab", "owl",
    "tree", "flower", "leaf", "cactus", "palm tree", "grass", "rose", "sunflower", "acorn", "pine cone",
    "sun", "moon", "star", "cloud", "rain", "snowman", "rainbow", "lightning", "mountain", "volcano",
    "island", "river", "wave", "beach", "desert", "cave", "planet", "comet", "snowflake", "tornado",
    "hat", "shoe", "boot", "sock", "glove", "scarf", "shirt", "dress", "trousers", "glasses",
    "ring", "crown", "watch", "umbrella", "bag", "backpack", "button", "zipper", "tie", "belt",
    "book", "pencil", "pen", "scissors", "ruler", "envelope", "stamp", "clock", "lamp", "candle",
    "chair", "table", "bed", "sofa", "mirror", "bathtub", "toothbrush", "comb", "key", "lock",
    "phone", "computer", "television", "camera", "radio", "guitar", "drum", "piano", "trumpet", "bell",
    "ball", "spinning top", "robot", "teddy bear", "dice", "puzzle", "yo-yo", "swing", "slide", "sandcastle",
    "hammer", "saw", "nail", "screw", "shovel", "bucket", "broom", "watering can", "axe", "magnet",
    "heart", "arrow", "flag", "map", "treasure", "gift", "cradle", "trophy", "medal", "ghost",
    "dragon", "unicorn", "pirate", "king", "witch", "wizard", "angel", "mermaid", "alien", "clown",
};
const int doodle_english_count = sizeof doodle_english / sizeof doodle_english[0];

const char *const doodle_french[] = {
    "pomme", "banane", "poire", "cerise", "raisin", "citron", "carotte", "citrouille", "champignon", "œuf",
    "pain", "fromage", "pizza", "gâteau", "biscuit", "glace", "sandwich", "croissant", "sucette", "baguette",
    "tasse", "théière", "bouteille", "verre", "fourchette", "cuillère", "couteau", "assiette", "bol", "poêle",
    "maison", "porte", "fenêtre", "toit", "cheminée", "barrière", "échelle", "escalier", "pont", "tour",
    "château", "tente", "igloo", "phare", "moulin", "église", "école", "magasin", "grange", "puits",
    "voiture", "bus", "train", "vélo", "avion", "bateau", "fusée", "camion", "tracteur", "hélicoptère",
    "voilier", "sous-marin", "trottinette", "skate", "roue", "ancre", "parachute", "ballon", "cerf-volant", "moto",
    "chat", "chien", "poisson", "oiseau", "cheval", "vache", "cochon", "mouton", "canard", "poule",
    "lapin", "souris", "serpent", "grenouille", "tortue", "escargot", "araignée", "abeille", "papillon", "coccinelle",
    "éléphant", "girafe", "lion", "singe", "pingouin", "baleine", "requin", "pieuvre", "crabe", "hibou",
    "arbre", "fleur", "feuille", "cactus", "palmier", "herbe", "rose", "tournesol", "gland", "sapin",
    "soleil", "lune", "étoile", "nuage", "pluie", "bonhomme de neige", "arc-en-ciel", "éclair", "montagne", "volcan",
    "île", "rivière", "vague", "plage", "désert", "grotte", "planète", "comète", "flocon", "tornade",
    "chapeau", "chaussure", "botte", "chaussette", "gant", "écharpe", "chemise", "robe", "pantalon", "lunettes",
    "bague", "couronne", "montre", "parapluie", "sac", "sac à dos", "bouton", "fermeture éclair", "cravate", "ceinture",
    "livre", "crayon", "stylo", "ciseaux", "règle", "enveloppe", "timbre", "horloge", "lampe", "bougie",
    "chaise", "table", "lit", "canapé", "miroir", "baignoire", "brosse à dents", "peigne", "clé", "cadenas",
    "téléphone", "ordinateur", "télévision", "appareil photo", "radio", "guitare", "tambour", "piano", "trompette", "cloche",
    "balle", "toupie", "robot", "ours en peluche", "dé", "puzzle", "yo-yo", "balançoire", "toboggan", "château de sable",
    "marteau", "scie", "clou", "vis", "pelle", "seau", "balai", "arrosoir", "hache", "aimant",
    "cœur", "flèche", "drapeau", "carte", "trésor", "cadeau", "berceau", "coupe", "médaille", "fantôme",
    "dragon", "licorne", "pirate", "roi", "sorcière", "magicien", "ange", "sirène", "extraterrestre", "clown",
};
const int doodle_french_count = sizeof doodle_french / sizeof doodle_french[0];
