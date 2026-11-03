/*
 * Copyright (c) 2000-2007, Elad Raz. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 *
 * Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 *
 * Neither the name of the copyright holder nor the names of its contributors
 * may be used to endorse or promote products derived from this software
 * without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE
 */


/*
 * tests.cpp
 *
 * Main module for all Vision uni-tests.
 * The uni-tests are small modules which test the normal behavior of the class.
 * Every test_*.cpp file declares one cTestObject subclass and a global
 * instance of it, which registers the module before main() starts.
 *
 * Author: Elad Raz <e@eladraz.com>
 */
#include "Vision/visionPrecompiled.h"
#include "xStl/types.h"
#include "xStl/os/os.h"
#include "xStl/data/char.h"
#include "xStl/data/list.h"
#include "xStl/except/trace.h"
#include "xStl/except/exception.h"
#include "xStl/stream/ioStream.h"
#include "tests.h"


/*
 * All the constructed classes are registered inside a link-list which executes
 * them.
 */
class tests_container{
public:
    static cList<cTestObject*>& get_tests()
    {
        static cList<cTestObject*> g_tests;
        return g_tests;
    }
};


/*
 * cTestObject constructor
 *
 * Register the class to the g_tests class
 */
cTestObject::cTestObject()
{
    tests_container::get_tests().append(this);
}


/*
 * main
 *
 * Scan all registered modules and execute them.
 */
int main(const int, const char**)
{
    uint32 modules_passed = 0;
    XSTL_TRY
    {
        uint32 total_counts = tests_container::get_tests().length();

        cout << endl;
        cout << "Welcome to Vision test module" << endl;
        cout << endl;
        cout << "The system contains tests for " << total_counts << " modules" << endl;
        cout << "Start tests execution" << endl << endl;


        // Spawn the tests.
        for (cList<cTestObject*>::iterator i = tests_container::get_tests().begin();
                                           i!= tests_container::get_tests().end();
                                           i++)
        {
            // Capture the test
            XSTL_TRY
            {
                #if defined(XSTL_CE) || defined(XSTL_LINUX)
                    cout << "Testing " << (*i)->getName() << "... ";
                    cout.flush();
                #endif
                (*i)->test();

                #if defined(XSTL_CE) || defined(XSTL_LINUX)
                cout << "OK!" << endl;
                #endif

                // all good...
                modules_passed++;
            }
            XSTL_CATCH (cException& e)
            {
                #if defined(XSTL_CE) || defined(XSTL_LINUX)
                cout << "FAILED!" << endl;
                #endif

                cout << endl << "Exception: " << e.getMessage() << " ("
                     << e.getID() << ')' << endl;
                cout << "Exception: Thrown at module "
                     << (*i)->getName() << endl;
            }
            XSTL_CATCH (...)
            {
                #if defined(XSTL_CE) || defined(XSTL_LINUX)
                cout << "FAILED!" << endl;
                #endif

                cout << endl << "Exception: Unknown exception thrown..." << endl;
                cout << "Exception: Thrown at module "
                     << (*i)->getName() << endl;
            }
            #if !(defined(XSTL_CE) || defined(XSTL_LINUX))
            cout << '.';
            cout.flush();
            #endif
        }

        cout << endl;

        if (modules_passed == total_counts)
        {
            cout << "OK!" << endl;
            return RC_OK;
        } else
        {
            cout << modules_passed << " out of " << total_counts << " passed ("
                 << ((modules_passed*100)/total_counts) << "%)" << endl;
            return RC_ERROR;
        }
    }
    XSTL_CATCH(...)
    {
        cout << "Unexpected error at tests module... "  << endl;
        cout << "During test #" << modules_passed<< endl;
        return RC_ERROR;
    }
}

bool cTestObject::isException = false;
