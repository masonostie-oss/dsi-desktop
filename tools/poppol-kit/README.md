PopPol training kit v5
======================

PopPol is the helper robot in DSi Desktop. His answers live in facts.txt
(the same file as sd:/_nds/poppol/facts.txt on the DSi). His "brain" is a
small ternary transformer (1.4M weights of -1, 0 and +1) that reads a
question and picks which facts.txt entry answers it, by printing one word:
"@" plus the entry's name. The desktop then answers from facts.txt itself,
so the brain can't make anything up.

The desktop ships with a brain built in. Use this kit when you add or change
facts and want the brain to know about them.

SETUP (once)
  Python 3.12 and PyTorch. On Windows:
       py install 3.12
       py -3.12 -m pip install numpy torch
  (For an NVIDIA card, install the CUDA build of torch from pytorch.org; a
  CPU works too, it just takes longer: about 15 minutes on 4 cores.)

EVERY TIME
  py -3.12 make_data.py --final      facts.txt etc. -> training data
  py -3.12 router.py train           trains, writes quick.ppm
  py -3.12 router.py gates           checks the DSi's integer maths matches

  Copy quick.ppm to the SD card as  sd:/_nds/poppol/brain.ppm  and copy your
  facts.txt to  sd:/_nds/poppol/facts.txt . The brain and the facts file must
  have the same @names. A brain.ppm on the card replaces the built-in one.

  To measure honestly, run make_data.py WITHOUT --final first: it holds some
  wordings back, and "router.py gates" then shows how often the brain picks
  the right entry for questions it never saw.

WHAT TO EDIT
  facts.txt           what's true (@name, ask:, say:, do:, confirm:)
  more_questions.txt  more ways people ask   (name | question)
  refusals.txt        questions he should answer with "I don't know"
  voice.txt           extra say: lines (only used by the old talking model)
  prompts.txt         prompts to get an AI chat to write wordings for you

FILES
  ppm_model.py   the model, word list, quick.ppm writer, and a simulator of
                 the DSi's exact integer maths
  make_data.py   builds the data;  router.py  trains and checks the brain
  train.py / gates.py   the older talking model (PopPol Lab 2), kept for
                 reference

LIMITS (set by the DSi engine)
  shape d192, 3 layers, 768 feed-forward, 128-token context
  up to 1536 words (question words + one per fact entry)
