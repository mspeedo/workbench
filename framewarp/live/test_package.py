"""Release runs always include a host. Only compatible test pushes may skip it."""
import os
import unittest
from unittest.mock import patch
import package as pkg

class Scope(unittest.TestCase):
    def scope(self, changed, branch=pkg.TEST, **options):
        env = dict(GITHUB_REF_NAME=branch, GITHUB_EVENT_NAME="push",
                   GITHUB_RUN_ATTEMPT="1", BEFORE="parent")
        env.update(options)
        with patch.dict(os.environ,env), patch.object(pkg,"git",side_effect=[b"parent\n",changed]):
            return pkg.full_build()

    def test_scope(self):
        engine=b"framewarp/live/calibrate.h\n"
        self.assertFalse(self.scope(engine))
        self.assertTrue(self.scope(engine, pkg.PROD))
        self.assertTrue(self.scope(engine+b"framewarp/live/host.h\n"))
        self.assertTrue(self.scope(engine+b"framewarp/live/abi.h\n"))
        self.assertTrue(self.scope(b"framewarp/fresh_mouse.h\n"))
        self.assertTrue(self.scope(b"framewarp/fg_lead.h\n"))
        self.assertTrue(self.scope(engine, BEFORE="different"))
        self.assertTrue(self.scope(engine, GITHUB_EVENT_NAME="workflow_dispatch"))
        self.assertTrue(self.scope(engine, GITHUB_RUN_ATTEMPT="2"))
        with self.assertRaises(ValueError):
            self.scope(engine,"other")

if __name__=="__main__":
    unittest.main()
